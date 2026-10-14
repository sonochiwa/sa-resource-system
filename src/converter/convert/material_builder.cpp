#include "converter/convert/material_builder.h"

#include "converter/ascii_text.h"
#include "converter/convert/colour_space.h"
#include "converter/convert/material_semantics.h"
#include "converter/convert/texture_hints.h"
#include "converter/json_writer.h"

#include <cstdio>

namespace convert {

namespace {

constexpr uint32_t kSlotNone = 0;
constexpr uint32_t kSlotBumpMap = 1;
constexpr uint32_t kSlotEnvMap = 2;
constexpr uint32_t kSlotDual = 4;
constexpr uint32_t kSlotUvTransform = 5;

struct Semantics {
    const char* paint = nullptr;
    const char* light = nullptr;
};

Semantics MaterialSemantics(const SourceMaterial& material) {
    Semantics semantics;
    const formats::Rgba& c = material.colour;
    semantics.paint = PaintSlotForColour(c.r, c.g, c.b);
    if (material.textured && SameTextureName(material.texture, kLightsTexture)) {
        semantics.light = LightForColour(c.r, c.g, c.b);
    }
    return semantics;
}

const formats::MaterialEffectSlot* EffectSlot(const SourceMaterial& material, uint32_t type) {
    if (!material.hasEffects) {
        return nullptr;
    }
    for (const formats::MaterialEffectSlot& slot : material.effects.slots) {
        if (slot.type == type) {
            return &slot;
        }
    }
    return nullptr;
}

std::string DisplayName(const SourceMaterial& material, const Semantics& semantics) {
    if (semantics.paint != nullptr) {
        return std::string("paint ") + semantics.paint;
    }
    if (semantics.light != nullptr) {
        return std::string("lamp ") + semantics.light;
    }
    if (material.textured) {
        return material.texture;
    }
    char text[32];
    std::snprintf(text, sizeof(text), "colour %02X%02X%02X%02X", material.colour.r,
                  material.colour.g, material.colour.b, material.colour.a);
    return text;
}

void WriteTextureFlags(JsonWriter& json, const SourceMaterial& material) {
    if (!material.textured) {
        return;
    }
    if (SameTextureName(material.texture, kPlateTexture)) {
        json.BoolField("plate", true);
    }
    if (SameTextureName(material.texture, kPlateBackTexture)) {
        json.BoolField("plateBack", true);
    }
    if (IsRemapTexture(material.texture)) {
        json.BoolField("remap", true);
    }
    if (SameTextureName(material.texture, kDirtTexture)) {
        json.BoolField("dirt", true);
    }
}

// A texture name a textureRef can hold as a name rather than a uri.
bool IsPlainTextureName(const std::string& name) {
    const std::string lower = ToLowerAscii(name);
    const bool png = lower.size() >= 4 && lower.compare(lower.size() - 4, 4, ".png") == 0;
    return !name.empty() && name.find_first_of("/\\") == std::string::npos && !png;
}

void WriteVec2(JsonWriter& json, const char* key, float x, float y) {
    json.BeginArrayField(key);
    json.Float(x);
    json.Float(y);
    json.EndArray();
}

void WriteReflection(JsonWriter& json, const formats::ReflectionMaterial& reflection) {
    WriteVec2(json, "scale", reflection.scaleX, reflection.scaleY);
    WriteVec2(json, "transScale", reflection.offsetX, reflection.offsetY);
    json.FloatField("shininess", reflection.shininess);
}

}

MaterialBuilder::MaterialBuilder(gltf::Document& target, TextureBinder& binder,
                                 std::vector<std::string>& conversionNotes)
    : document(target), textures(binder), notes(conversionNotes) {}

std::string MaterialBuilder::UniqueName(const std::string& base) {
    const int uses = ++nameUses[ToLowerAscii(base)];
    return uses == 1 ? base : base + " " + std::to_string(uses);
}

// A texture reference for an effect texture: the glb image or shared uri, or,
// for a name no dictionary of the model holds, the name as stored, which the
// game resolves to no texture as it does for the DFF.
bool MaterialBuilder::EffectTexture(const std::string& name, const std::string& what,
                                    const std::string& where, std::string& reference,
                                    std::string& error) {
    if (textures.ReferenceFor(name, reference, error)) {
        return true;
    }
    if (!IsPlainTextureName(name)) {
        error = where + ": " + what + ": " + error;
        return false;
    }
    notes.push_back(where + ": " + what + ": " + error + "; kept by name, the game finds none");
    error.clear();
    reference = name;
    return true;
}

bool MaterialBuilder::WriteEnvMap(JsonWriter& json, const SourceMaterial& material,
                                  const std::string& where, std::string& error) {
    const formats::MaterialEffectSlot* env = EffectSlot(material, kSlotEnvMap);
    if (env == nullptr) {
        // The Reflection Material plugin without an environment map: the
        // engine reads nothing of it, but the vanilla values are kept.
        if (material.hasReflection) {
            json.BeginObjectField("reflection");
            WriteReflection(json, material.reflection);
            json.EndObject();
        }
        return true;
    }
    json.BeginObjectField("envMap");
    if (env->hasTexture[0]) {
        std::string reference;
        if (!EffectTexture(env->textures[0], "environment map", where, reference, error)) {
            return false;
        }
        json.StringField("mode", EnvMapModeForTexture(env->textures[0]));
        json.StringField("texture", reference);
    } else {
        json.StringField("mode", "camera");
    }
    json.FloatField("coefficient", env->coefficient);
    json.BoolField("framebufferAlpha", env->frameBufferAlpha != 0);
    if (material.hasReflection) {
        WriteReflection(json, material.reflection);
    }
    json.EndObject();
    return true;
}

// The Specular Material plugin as stored, an empty texture name included.
bool MaterialBuilder::WriteSpecular(JsonWriter& json, const SourceMaterial& material,
                                    const std::string& where, std::string& error) {
    if (!material.hasSpecularMaterial) {
        return true;
    }
    std::string reference;
    if (!material.specularMaterial.texture.empty() &&
        !EffectTexture(material.specularMaterial.texture, "specular", where, reference, error)) {
        return false;
    }
    json.BeginObjectField("specular");
    json.FloatField("factor", material.specularMaterial.level);
    if (!reference.empty()) {
        json.StringField("texture", reference);
    }
    json.EndObject();
    return true;
}

// MatFX dual texture and bump map, as the material's MatFX plugin stores
// them.
bool MaterialBuilder::WriteMatFx(JsonWriter& json, const SourceMaterial& material,
                                 const std::string& where, std::string& error) {
    std::string reference;
    if (const formats::MaterialEffectSlot* dual = EffectSlot(material, kSlotDual)) {
        json.BeginObjectField("dualTexture");
        if (dual->hasTexture[0]) {
            if (!EffectTexture(dual->textures[0], "dual texture", where, reference, error)) {
                return false;
            }
            json.StringField("texture", reference);
        }
        json.UIntField("sourceBlend", dual->sourceBlend);
        json.UIntField("destinationBlend", dual->destinationBlend);
        json.EndObject();
    }
    if (const formats::MaterialEffectSlot* bump = EffectSlot(material, kSlotBumpMap)) {
        json.BeginObjectField("bumpMap");
        json.FloatField("coefficient", bump->coefficient);
        const char* keys[] = {"bumpedTexture", "texture"};
        for (size_t i = 0; i < 2; ++i) {
            if (!bump->hasTexture[i]) {
                continue;
            }
            if (!EffectTexture(bump->textures[i], "bump map", where, reference, error)) {
                return false;
            }
            json.StringField(keys[i], reference);
        }
        json.EndObject();
    }
    return true;
}

// Hints per texture slot, from the vanilla raster each slot resolves to; a
// paintjob copy takes the base colour hint of its paintjob texture.
void MaterialBuilder::WriteTextureHints(JsonWriter& json, const SourceMaterial& material,
                                        const TextureImage* paintjob) {
    const auto effectTexture = [&](uint32_t type, size_t index) -> const TextureImage* {
        const formats::MaterialEffectSlot* slot = EffectSlot(material, type);
        return slot != nullptr && slot->hasTexture[index] ? textures.Resolve(slot->textures[index])
                                                          : nullptr;
    };
    const TextureImage* baseColor = paintjob != nullptr ? paintjob
                                    : material.textured ? textures.Resolve(material.texture)
                                                        : nullptr;
    const TextureImage* specular =
        material.hasSpecularMaterial && !material.specularMaterial.texture.empty()
            ? textures.Resolve(material.specularMaterial.texture)
            : nullptr;
    // Only the base colour texture has a glTF sampler; the others carry
    // their sampling in the hint.
    const struct {
        const char* slot;
        const TextureImage* texture;
        bool extrasOnly;
    } slots[] = {
        {"baseColor", baseColor, false},
        {"envMap", effectTexture(kSlotEnvMap, 0), true},
        {"specular", specular, true},
        {"dualTexture", effectTexture(kSlotDual, 0), true},
        {"bumpMap", effectTexture(kSlotBumpMap, 1), true},
        {"bumpedTexture", effectTexture(kSlotBumpMap, 0), true},
    };
    bool any = false;
    for (const auto& slot : slots) {
        any = any || slot.texture != nullptr;
    }
    if (!any) {
        return;
    }
    json.BeginObjectField("textureHints");
    for (const auto& slot : slots) {
        if (slot.texture != nullptr) {
            WriteTextureHint(json, slot.slot, *slot.texture, slot.extrasOnly);
        }
    }
    json.EndObject();
}

// Animations in slot order; the six stored key frame values are kept as the
// uv array (format.md 6.4).
void MaterialBuilder::WriteUvAnimations(JsonWriter& json, const SourceMaterial& material,
                                        const std::string& where) {
    if (material.uvAnimations.empty()) {
        return;
    }
    json.BeginArrayField("uvAnimations");
    size_t written = 0;
    for (size_t i = 0; i < material.uvAnimations.size(); ++i) {
        const formats::UvAnimSlot& slot = material.uvAnimations[i];
        const formats::UvAnimation* animation = nullptr;
        for (size_t a = 0; uvAnimations != nullptr && a < uvAnimations->size(); ++a) {
            if (ToLowerAscii((*uvAnimations)[a].name) == ToLowerAscii(slot.name)) {
                animation = &(*uvAnimations)[a];
                break;
            }
        }
        json.BeginObject();
        json.StringField("name", animation != nullptr ? animation->name : slot.name);
        if (slot.slot != written++) {
            json.UIntField("slot", slot.slot);
        }
        // The engine plays its placeholder for a name the dictionary lacks
        // (format.md 6.4); the entry keeps the name only.
        if (animation == nullptr) {
            notes.push_back(where + ": UV animation " + slot.name +
                            " is not in the dictionary; the engine plays an identity "
                            "placeholder, kept as the name without keys");
            json.EndObject();
            continue;
        }
        json.FloatField("duration", animation->duration);
        if (animation->typeId == 0x1C0) {
            json.StringField("interpolation", "linear");
        }
        json.BeginArrayField("keys");
        for (const formats::UvAnimKeyFrame& frame : animation->frames) {
            json.BeginObject();
            json.FloatField("time", frame.time);
            json.BeginArrayField("uv");
            for (float value : frame.uv) {
                json.Float(value);
            }
            json.EndArray();
            json.EndObject();
        }
        json.EndArray();
        json.EndObject();
    }
    json.EndArray();
}

void MaterialBuilder::NoteOtherEffects(const SourceMaterial& material, const std::string& where) {
    if (!material.hasEffects) {
        return;
    }
    for (const formats::MaterialEffectSlot& slot : material.effects.slots) {
        // The UV transform effect plays the material's UV animations; the
        // loader enables it for materials with uvAnimations.
        const bool derived = slot.type == kSlotUvTransform && !material.uvAnimations.empty();
        const bool written =
            slot.type == kSlotEnvMap || slot.type == kSlotDual || slot.type == kSlotBumpMap;
        if (slot.type != kSlotNone && !written && !derived) {
            notes.push_back(where + ": MatFX " + formats::MaterialEffectName(slot.type) +
                            " is not converted");
        }
    }
}

bool MaterialBuilder::BuildExtras(const SourceMaterial& material, const std::string& where,
                                  const TextureImage* paintjob, std::string& extras,
                                  std::string& error) {
    const Semantics semantics = vehicleConventions ? MaterialSemantics(material) : Semantics{};
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    if (semantics.paint != nullptr) {
        json.StringField("paint", semantics.paint);
    } else if (semantics.light != nullptr) {
        json.StringField("light", semantics.light);
    }
    if (semantics.paint != nullptr || semantics.light != nullptr) {
        json.BeginArrayField("legacyColor");
        json.UInt(material.colour.r);
        json.UInt(material.colour.g);
        json.UInt(material.colour.b);
        json.EndArray();
    }
    if (vehicleConventions) {
        WriteTextureFlags(json, material);
    }
    if (material.tagLayer) {
        json.BoolField("tagLayer", true);
    }
    json.BeginObjectField("surfaceProperties");
    json.FloatField("ambient", material.ambient);
    json.FloatField("diffuse", material.diffuse);
    json.FloatField("specular", material.specular);
    json.EndObject();
    if (!WriteEnvMap(json, material, where, error) ||
        !WriteSpecular(json, material, where, error) || !WriteMatFx(json, material, where, error)) {
        return false;
    }
    if (material.hasBreakableColour) {
        json.BeginArrayField("breakableColor");
        for (float channel : material.breakableColour) {
            json.Float(channel);
        }
        json.EndArray();
    }
    WriteUvAnimations(json, material, where);
    WriteTextureHints(json, material, paintjob);
    NoteOtherEffects(material, where);
    json.EndObject();
    json.EndObject();
    extras = json.Text();
    return true;
}

bool MaterialBuilder::MaterialFor(const SourceMaterial& material, const std::string& where,
                                  int& index, std::string& error) {
    const Semantics semantics = vehicleConventions ? MaterialSemantics(material) : Semantics{};
    gltf::Material result;
    const formats::Rgba& c = material.colour;
    const bool magic = semantics.paint != nullptr || semantics.light != nullptr;
    // Paint and lamp colours are replaced at runtime; the file keeps white.
    // The other colours are sRGB bytes, which glTF stores linear.
    result.baseColor = {magic ? 1.0f : static_cast<float>(ToLinear(c.r)),
                        magic ? 1.0f : static_cast<float>(ToLinear(c.g)),
                        magic ? 1.0f : static_cast<float>(ToLinear(c.b)), c.a / 255.0f};
    bool textureAlpha = false;
    if (material.textured) {
        std::string textureError;
        result.baseColorTexture = textures.TextureFor(material.texture, textureError);
        if (!textureError.empty()) {
            error = where + ": " + textureError;
            return false;
        }
        if (result.baseColorTexture < 0) {
            notes.push_back(where + ": texture " + material.texture +
                            " is in no dictionary the model uses; dropped");
        } else {
            textureAlpha = textures.Resolve(material.texture)->hasAlpha;
        }
    }
    // Lamp lenses carry the lit texture as emissive for editors; the engine
    // swaps in its own vehiclelightson128 (format.md 7.5).
    if (semantics.light != nullptr) {
        std::string textureError;
        result.emissiveTexture = textures.TextureFor(kLightsOnTexture, textureError);
        result.emissiveTexCoord = result.baseColorTexCoord;
        if (!textureError.empty()) {
            error = where + ": " + textureError;
            return false;
        }
    }
    result.alphaMode = c.a < 255 || textureAlpha ? gltf::AlphaMode::Blend : gltf::AlphaMode::Opaque;
    if (!BuildExtras(material, where, nullptr, result.extras, error)) {
        return false;
    }
    char colour[16];
    std::snprintf(colour, sizeof(colour), "%02X%02X%02X%02X", c.r, c.g, c.b, c.a);
    const std::string key = std::string(colour) + "|" + std::to_string(result.baseColorTexture) +
                            "|" + result.extras;
    const auto found = byContent.find(key);
    if (found != byContent.end()) {
        index = found->second;
        return true;
    }
    if (material.textured && IsRemapTexture(material.texture)) {
        remapMaterials.emplace(static_cast<int>(document.materials.size()), material);
    }
    result.name = UniqueName(DisplayName(material, semantics));
    document.materials.push_back(result);
    index = static_cast<int>(document.materials.size() - 1);
    byContent.emplace(key, index);
    return true;
}

int MaterialBuilder::PaintjobCopy(int material, int texture, const TextureImage& paintjob,
                                  const std::string& variant, std::string& error) {
    gltf::Material copy = document.materials[static_cast<size_t>(material)];
    copy.name = UniqueName(copy.name + " " + variant);
    copy.baseColorTexture = texture;
    if (paintjob.hasAlpha) {
        copy.alphaMode = gltf::AlphaMode::Blend;
    }
    if (!BuildExtras(remapMaterials.at(material), "paintjob " + variant, &paintjob, copy.extras,
                     error)) {
        return -1;
    }
    document.materials.push_back(copy);
    return static_cast<int>(document.materials.size() - 1);
}

}
