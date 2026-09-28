#include "model/extras.h"

#include "core/json.h"
#include "core/log.h"

#include <cctype>
#include <cstring>
#include <utility>

namespace model {
namespace {

// Parses the extras JSON and returns its gtasa object, or nullptr.
const core::JsonValue* Gtasa(const char* json, core::JsonValue& document) {
    if (!json) {
        return nullptr;
    }
    std::string error;
    if (!core::ParseJson(json, std::strlen(json), document, error)) {
        core::Log("extras: %s", error.c_str());
        return nullptr;
    }
    const core::JsonValue* gtasa = document.Find("gtasa");
    return gtasa && gtasa->IsObject() ? gtasa : nullptr;
}

void ReadPair(const core::JsonValue& object, const char* key, float (&out)[2]) {
    const core::JsonValue* value = object.Find(key);
    if (value && value->IsArray() && value->Items().size() == 2) {
        out[0] = static_cast<float>(value->Items()[0].AsNumber(out[0]));
        out[1] = static_cast<float>(value->Items()[1].AsNumber(out[1]));
    }
}

EnvMapExtras ParseEnvMap(const core::JsonValue* value) {
    EnvMapExtras env;
    if (!value || !value->IsObject()) {
        return env;
    }
    env.present = true;
    env.texture = value->StringOr("texture", "");
    env.mode = value->StringOr("mode", "camera");
    env.coefficient = static_cast<float>(value->NumberOr("coefficient", 1.0));
    env.frameBufferAlpha = value->BoolOr("framebufferAlpha", false);
    env.shininess = static_cast<float>(value->NumberOr("shininess", 0.0));
    ReadPair(*value, "scale", env.scale);
    ReadPair(*value, "transScale", env.transScale);
    env.reflectionValues = value->Find("shininess") || value->Find("scale") ||
                           value->Find("transScale");
    return env;
}

ReflectionExtras ParseReflection(const core::JsonValue* value) {
    ReflectionExtras reflection;
    if (!value || !value->IsObject()) {
        return reflection;
    }
    reflection.present = true;
    reflection.shininess = static_cast<float>(value->NumberOr("shininess", 0.0));
    ReadPair(*value, "scale", reflection.scale);
    ReadPair(*value, "transScale", reflection.transScale);
    return reflection;
}

SpecularExtras ParseSpecular(const core::JsonValue* value) {
    SpecularExtras specular;
    if (!value || !value->IsObject()) {
        return specular;
    }
    specular.factor = static_cast<float>(value->NumberOr("factor", 0.0));
    specular.texture = value->StringOr("texture", "");
    specular.present = specular.factor != 0.0f && !specular.texture.empty();
    return specular;
}

TextureHint ParseHint(const core::JsonValue* hints, const char* slot) {
    TextureHint hint;
    const core::JsonValue* value = hints ? hints->Find(slot) : nullptr;
    if (!value || !value->IsObject()) {
        return hint;
    }
    const std::string compression = value->StringOr("compression", "auto");
    if (compression == "none" || compression == "bc1" || compression == "bc2" ||
        compression == "bc3") {
        hint.compression = compression;
        hint.explicitCompression = true;
    } else if (compression != "auto") {
        core::Log("textureHints %s: unknown compression %s; auto used", slot, compression.c_str());
    }
    hint.mipmaps = value->BoolOr("mipmaps", true);
    return hint;
}

TextureHints ParseHints(const core::JsonValue* hints) {
    TextureHint normal = ParseHint(hints, "normal");
    normal.normalMap = true;
    return {ParseHint(hints, "baseColor"),         ParseHint(hints, "envMap"),
            ParseHint(hints, "specular"),          ParseHint(hints, "metallicRoughness"),
            normal,                                ParseHint(hints, "occlusion"),
            ParseHint(hints, "emissive")};
}

// Pipeline Set plugin IDs of the PC game (format.md 4.4); "default" leaves
// the choice to the model type.
uint32_t PipelineId(const std::string& name) {
    constexpr std::pair<const char*, uint32_t> kPipelines[] = {
        {"buildingDayNight", 0x53F20098},
        {"vehicle", 0x53F2009A},
        {"building", 0x53F2009C},
    };
    for (const auto& [pipeline, id] : kPipelines) {
        if (name == pipeline) {
            return id;
        }
    }
    if (!name.empty() && name != "default") {
        core::Log("mesh pipeline %s is unknown; default used", name.c_str());
    }
    return 0;
}

}  // namespace

NodeExtras ParseNodeExtras(const char* json) {
    NodeExtras extras;
    core::JsonValue document;
    const core::JsonValue* gtasa = Gtasa(json, document);
    if (!gtasa) {
        return extras;
    }
    extras.present = true;
    extras.role = gtasa->StringOr("role", "");
    extras.side = gtasa->StringOr("side", "");
    extras.index = static_cast<int>(gtasa->NumberOr("index", 0.0));
    extras.state = gtasa->StringOr("state", "");
    extras.lod = gtasa->StringOr("lod", "");
    extras.motion = gtasa->StringOr("motion", "");
    extras.renderPath = gtasa->StringOr("renderPath", "");
    extras.dummy = gtasa->StringOr("dummy", "");
    extras.upgradeSlot = gtasa->StringOr("upgradeSlot", "");
    extras.boneId = static_cast<int>(gtasa->NumberOr("boneId", -1.0));
    extras.bodyShape = gtasa->StringOr("bodyShape", "");
    extras.formatVersion = static_cast<int>(gtasa->NumberOr("formatVersion", 0.0));
    extras.effect = gtasa->Find("effect") != nullptr;
    extras.corona = gtasa->Find("corona") != nullptr;
    extras.collision = gtasa->Find("collision") != nullptr;
    return extras;
}

MeshExtras ParseMeshExtras(const char* json) {
    MeshExtras extras;
    core::JsonValue document;
    const core::JsonValue* gtasa = Gtasa(json, document);
    if (gtasa) {
        extras.normals = gtasa->BoolOr("normals", true);
        extras.lit = gtasa->BoolOr("lit", true);
        extras.pipeline = PipelineId(gtasa->StringOr("pipeline", ""));
    }
    return extras;
}

MaterialExtras ParseMaterialExtras(const char* json) {
    MaterialExtras extras;
    core::JsonValue document;
    const core::JsonValue* gtasa = Gtasa(json, document);
    if (!gtasa) {
        return extras;
    }
    extras.paint = gtasa->StringOr("paint", "");
    extras.light = gtasa->StringOr("light", "");
    extras.plate = gtasa->BoolOr("plate", false);
    extras.plateBack = gtasa->BoolOr("plateBack", false);
    extras.remap = gtasa->BoolOr("remap", false);
    extras.dirt = gtasa->BoolOr("dirt", false);
    extras.hints = ParseHints(gtasa->Find("textureHints"));
    extras.uvAnimations = gtasa->Find("uvAnimations") != nullptr;
    if (const core::JsonValue* surface = gtasa->Find("surfaceProperties")) {
        extras.ambient = static_cast<float>(surface->NumberOr("ambient", 1.0));
        extras.diffuse = static_cast<float>(surface->NumberOr("diffuse", 1.0));
        extras.specular = static_cast<float>(surface->NumberOr("specular", 1.0));
    }
    extras.envMap = ParseEnvMap(gtasa->Find("envMap"));
    extras.reflection = ParseReflection(gtasa->Find("reflection"));
    extras.specularMap = ParseSpecular(gtasa->Find("specular"));
    return extras;
}

std::string TextureRefName(const std::string& reference) {
    const bool isUri = reference.find('/') != std::string::npos ||
                       (reference.size() > 4 &&
                        reference.compare(reference.size() - 4, 4, ".png") == 0);
    if (!isUri) {
        return StripBlenderSuffix(reference);
    }
    std::string stem = reference.substr(reference.find_last_of("/\\") + 1);
    const size_t dot = stem.find_last_of('.');
    if (dot != std::string::npos) {
        stem.erase(dot);
    }
    return stem;
}

std::string StripBlenderSuffix(const std::string& name) {
    const size_t dot = name.find_last_of('.');
    if (dot == std::string::npos || name.size() - dot != 4) {
        return name;
    }
    for (size_t i = dot + 1; i < name.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(name[i]))) {
            return name;
        }
    }
    return name.substr(0, dot);
}

}  // namespace model
