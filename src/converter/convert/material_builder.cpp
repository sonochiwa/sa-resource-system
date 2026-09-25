#include "converter/convert/material_builder.h"

#include "converter/ascii_text.h"
#include "converter/convert/material_semantics.h"
#include "converter/json_writer.h"

#include <cstdio>

namespace convert {

namespace {

constexpr uint32_t kSlotEnvMap = 2;
constexpr uint32_t kSlotNone = 0;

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
        droppedReflections += material.hasReflection ? 1 : 0;
        return true;
    }
    if (!env->hasTexture[0]) {
        notes.push_back(where + ": environment map without a texture is not converted");
        return true;
    }
    std::string reference;
    if (!textures.ReferenceFor(env->textures[0], reference, error)) {
        error = where + ": environment map: " + error;
        return false;
    }
    json.BeginObjectField("envMap");
    json.StringField("texture", reference);
    json.FloatField("coefficient", env->coefficient);
    json.BoolField("framebufferAlpha", env->frameBufferAlpha != 0);
    json.StringField("mode", EnvMapModeForTexture(env->textures[0]));
    if (material.hasReflection) {
        WriteVec2(json, "scale", material.reflection.scaleX, material.reflection.scaleY);
        WriteVec2(json, "transScale", material.reflection.offsetX, material.reflection.offsetY);
        json.FloatField("shininess", material.reflection.shininess);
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
        error = where + ": specular: " + error;
        return false;
    }
    json.BeginObjectField("specular");
    json.FloatField("factor", material.specularMaterial.level);
    json.StringField("texture", reference);
    json.EndObject();
    return true;
}

void MaterialBuilder::NoteOtherEffects(const SourceMaterial& material, const std::string& where) {
    if (!material.hasEffects) {
        return;
    }
    for (const formats::MaterialEffectSlot& slot : material.effects.slots) {
        if (slot.type != kSlotNone && slot.type != kSlotEnvMap) {
            notes.push_back(where + ": MatFX " + formats::MaterialEffectName(slot.type) +
                            " is not converted");
        }
    }
}

bool MaterialBuilder::BuildExtras(const SourceMaterial& material, const std::string& where,
                                  std::string& extras, std::string& error) {
    const Semantics semantics = MaterialSemantics(material);
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    if (semantics.paint != nullptr) {
        json.StringField("paint", semantics.paint);
    } else if (semantics.light != nullptr) {
        json.StringField("light", semantics.light);
    }
    WriteTextureFlags(json, material);
    json.BeginObjectField("surfaceProperties");
    json.FloatField("ambient", material.ambient);
    json.FloatField("diffuse", material.diffuse);
    json.FloatField("specular", material.specular);
    json.EndObject();
    if (!WriteEnvMap(json, material, where, error) ||
        !WriteSpecular(json, material, where, error)) {
        return false;
    }
    NoteOtherEffects(material, where);
    json.EndObject();
    json.EndObject();
    extras = json.Text();
    return true;
}
bool MaterialBuilder::MaterialFor(const SourceMaterial& material, const std::string& where,
                                  int& index, std::string& error) {
    const Semantics semantics = MaterialSemantics(material);
    gltf::Material result;
    const formats::Rgba& c = material.colour;
    const bool magic = semantics.paint != nullptr || semantics.light != nullptr;
    // Paint and lamp colours are replaced at runtime; the file keeps white.
    result.baseColor = {magic ? 1.0f : c.r / 255.0f, magic ? 1.0f : c.g / 255.0f,
                        magic ? 1.0f : c.b / 255.0f, c.a / 255.0f};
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
                            " is in neither vehicle.txd nor the model's dictionary; dropped");
        } else {
            textureAlpha = textures.Resolve(material.texture)->hasAlpha;
        }
    }
    result.alphaMode = c.a < 255 || textureAlpha ? gltf::AlphaMode::Blend : gltf::AlphaMode::Opaque;
    if (!BuildExtras(material, where, result.extras, error)) {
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
    result.name = UniqueName(DisplayName(material, semantics));
    document.materials.push_back(result);
    index = static_cast<int>(document.materials.size() - 1);
    byContent.emplace(key, index);
    return true;
}

}
