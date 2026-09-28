#include "converter/convert/material_builder.h"

#include "converter/ascii_text.h"
#include "converter/convert/colour_space.h"
#include "converter/convert/material_semantics.h"
#include "converter/convert/texture_hints.h"
#include "converter/json_writer.h"

#include <cstdio>

namespace convert {

namespace {

constexpr uint32_t kSlotEnvMap = 2;
constexpr uint32_t kSlotNone = 0;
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

const formats::MaterialEffectSlot* EnvSlot(const SourceMaterial& material) {
    if (!material.hasEffects) {
        return nullptr;
    }
    for (const formats::MaterialEffectSlot& slot : material.effects.slots) {
        if (slot.type == kSlotEnvMap) {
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

bool MaterialBuilder::WriteEnvMap(JsonWriter& json, const SourceMaterial& material,
                                  const std::string& where, std::string& error) {
    const formats::MaterialEffectSlot* env = EnvSlot(material);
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
        if (!textures.ReferenceFor(env->textures[0], reference, error)) {
            if (!dropUnresolved) {
                error = where + ": environment map: " + error;
                return false;
            }
            notes.push_back(where + ": environment map: " + error + "; dropped");
            error.clear();
        }
        json.StringField("mode", EnvMapModeForTexture(env->textures[0]));
        if (!reference.empty()) {
            json.StringField("texture", reference);
        }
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

bool MaterialBuilder::WriteSpecular(JsonWriter& json, const SourceMaterial& material,
                                    const std::string& where, std::string& error) {
    if (!material.hasSpecularMaterial) {
        return true;
    }
    if (material.specularMaterial.texture.empty()) {
        notes.push_back(where + ": specular material without a texture dropped");
        return true;
    }
    std::string reference;
    if (!textures.ReferenceFor(material.specularMaterial.texture, reference, error)) {
        if (!dropUnresolved) {
            error = where + ": specular: " + error;
            return false;
        }
        notes.push_back(where + ": specular material dropped: " + error);
        error.clear();
        return true;
    }
    json.BeginObjectField("specular");
    json.FloatField("factor", material.specularMaterial.level);
    json.StringField("texture", reference);
    json.EndObject();
    return true;
}

// Hints per texture slot, from the vanilla raster each slot resolves to; a
// paintjob copy takes the base colour hint of its paintjob texture.
void MaterialBuilder::WriteTextureHints(JsonWriter& json, const SourceMaterial& material,
                                        const TextureImage* paintjob) {
    const formats::MaterialEffectSlot* env = EnvSlot(material);
    const TextureImage* baseColor = paintjob != nullptr ? paintjob
                                    : material.textured ? textures.Resolve(material.texture)
                                                        : nullptr;
    const TextureImage* envMap =
        env != nullptr && env->hasTexture[0] ? textures.Resolve(env->textures[0]) : nullptr;
    const TextureImage* specular =
        material.hasSpecularMaterial && !material.specularMaterial.texture.empty()
            ? textures.Resolve(material.specularMaterial.texture)
            : nullptr;
    if (baseColor == nullptr && envMap == nullptr && specular == nullptr) {
        return;
    }
    json.BeginObjectField("textureHints");
    const std::pair<const char*, const TextureImage*> slots[] = {
        {"baseColor", baseColor}, {"envMap", envMap}, {"specular", specular}};
    for (const auto& [slot, texture] : slots) {
        if (texture != nullptr) {
            WriteTextureHint(json, slot, *texture);
        }
    }
    json.EndObject();
}

// Animations in slot order; the six stored key frame values are kept as the
// uv array (format.md 4.5).
void MaterialBuilder::WriteUvAnimations(JsonWriter& json, const SourceMaterial& material,
                                        const std::string& where) {
    if (material.uvAnimations.empty()) {
        return;
    }
    json.BeginArrayField("uvAnimations");
    for (size_t i = 0; i < material.uvAnimations.size(); ++i) {
        const formats::UvAnimSlot& slot = material.uvAnimations[i];
        if (slot.slot != i) {
            notes.push_back(where + ": UV animation " + slot.name + " plays in slot " +
                            std::to_string(slot.slot) + "; written as slot " + std::to_string(i));
        }
        const formats::UvAnimation* animation = nullptr;
        for (size_t a = 0; uvAnimations != nullptr && a < uvAnimations->size(); ++a) {
            if (ToLowerAscii((*uvAnimations)[a].name) == ToLowerAscii(slot.name)) {
                animation = &(*uvAnimations)[a];
                break;
            }
        }
        if (animation == nullptr) {
            notes.push_back(where + ": UV animation " + slot.name +
                            " is not in the dictionary; dropped");
            continue;
        }
        json.BeginObject();
        json.StringField("name", animation->name);
        json.FloatField("duration", animation->duration);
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
        if (slot.type != kSlotNone && slot.type != kSlotEnvMap && !derived) {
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
        !WriteSpecular(json, material, where, error)) {
        return false;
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
    // swaps in its own vehiclelightson128 (format.md 5.5).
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
