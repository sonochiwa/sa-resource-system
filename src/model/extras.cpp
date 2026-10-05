#include "model/extras.h"

#include "core/json.h"
#include "core/log.h"
#include "vfs/logical_path.h"

#include <cctype>
#include <cstring>
#include <vector>

namespace model {
namespace {

// Pipeline Set plugin IDs (0x253F2F3) of the mesh pipeline values.
constexpr uint32_t kPipelineBuilding = 0x53F2009C;
constexpr uint32_t kPipelineBuildingDayNight = 0x53F20098;
constexpr uint32_t kPipelineVehicle = 0x53F2009A;

uint32_t PipelineId(const std::string& name) {
    return name == "building"           ? kPipelineBuilding
           : name == "buildingDayNight" ? kPipelineBuildingDayNight
           : name == "vehicle"          ? kPipelineVehicle
                                        : 0;
}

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
    env.reflection = value->Find("scale") || value->Find("transScale") || value->Find("shininess");
    env.shininess = static_cast<float>(value->NumberOr("shininess", 1.0));
    ReadPair(*value, "scale", env.scale);
    ReadPair(*value, "transScale", env.transScale);
    return env;
}

ReflectionExtras ParseReflection(const core::JsonValue* value) {
    ReflectionExtras reflection;
    if (!value || !value->IsObject()) {
        return reflection;
    }
    reflection.present = true;
    reflection.shininess = static_cast<float>(value->NumberOr("shininess", 1.0));
    ReadPair(*value, "scale", reflection.scale);
    ReadPair(*value, "transScale", reflection.transScale);
    return reflection;
}

SpecularExtras ParseSpecular(const core::JsonValue* value) {
    SpecularExtras specular;
    if (!value || !value->IsObject()) {
        return specular;
    }
    specular.present = true;
    specular.factor = static_cast<float>(value->NumberOr("factor", 0.0));
    specular.texture = value->StringOr("texture", "");
    return specular;
}

DualTextureExtras ParseDualTexture(const core::JsonValue* value) {
    DualTextureExtras dual;
    if (!value || !value->IsObject()) {
        return dual;
    }
    dual.present = true;
    dual.texture = value->StringOr("texture", "");
    dual.sourceBlend = static_cast<int32_t>(value->NumberOr("sourceBlend", 0.0));
    dual.destinationBlend = static_cast<int32_t>(value->NumberOr("destinationBlend", 0.0));
    return dual;
}

BumpMapExtras ParseBumpMap(const core::JsonValue* value) {
    BumpMapExtras bump;
    if (!value || !value->IsObject()) {
        return bump;
    }
    bump.present = true;
    bump.coefficient = static_cast<float>(value->NumberOr("coefficient", 0.0));
    bump.texture = value->StringOr("texture", "");
    bump.bumpedTexture = value->StringOr("bumpedTexture", "");
    return bump;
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
    hint.filterMode = static_cast<int>(value->NumberOr("filterMode", -1.0));
    hint.addressU = static_cast<int>(value->NumberOr("addressU", -1.0));
    hint.addressV = static_cast<int>(value->NumberOr("addressV", -1.0));
    return hint;
}

TextureHints ParseHints(const core::JsonValue* hints) {
    TextureHint normal = ParseHint(hints, "normal");
    normal.normalMap = true;
    TextureHint metallicRoughness = ParseHint(hints, "metallicRoughness");
    metallicRoughness.data = true;
    TextureHint occlusion = ParseHint(hints, "occlusion");
    occlusion.data = true;
    return {ParseHint(hints, "baseColor"),   ParseHint(hints, "envMap"),
            ParseHint(hints, "specular"),    ParseHint(hints, "dualTexture"),
            ParseHint(hints, "bumpMap"),     ParseHint(hints, "bumpedTexture"),
            metallicRoughness,               normal,
            occlusion,                       ParseHint(hints, "emissive")};
}

}  // namespace

core::JsonValue ParseRootData(const char* json) {
    core::JsonValue document;
    const core::JsonValue* gtasa = Gtasa(json, document);
    return gtasa ? *gtasa : core::JsonValue();
}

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
    const core::JsonValue* words = gtasa->Find("inverseBindWords");
    if (words && words->IsArray() && words->Items().size() == extras.inverseBindWords.size()) {
        for (size_t w = 0; w < extras.inverseBindWords.size(); ++w) {
            extras.inverseBindWords[w] = static_cast<uint32_t>(words->Items()[w].AsNumber(0.0));
        }
    }
    extras.hierarchyFlags = static_cast<uint32_t>(gtasa->NumberOr("hierarchyFlags", 0.0));
    extras.keyFrameSize = static_cast<int32_t>(gtasa->NumberOr("keyFrameSize", 36.0));
    extras.bodyShape = gtasa->StringOr("bodyShape", "");
    extras.effect = gtasa->Find("effect") != nullptr;
    extras.corona = gtasa->Find("corona") != nullptr;
    extras.collision = gtasa->Find("collision") != nullptr;
    return extras;
}

bool IsSlotPermutation(const std::vector<int>& slots, size_t primitives) {
    std::vector<bool> taken(primitives, false);
    if (slots.size() != primitives) {
        return false;
    }
    for (const int slot : slots) {
        if (slot < 0 || static_cast<size_t>(slot) >= primitives || taken[slot]) {
            return false;
        }
        taken[slot] = true;
    }
    return true;
}

MeshExtras ParseMeshExtras(const char* json) {
    MeshExtras extras;
    core::JsonValue document;
    const core::JsonValue* gtasa = Gtasa(json, document);
    if (gtasa) {
        extras.normals = gtasa->BoolOr("normals", true);
        extras.lit = gtasa->BoolOr("lit", true);
        extras.pipeline = PipelineId(gtasa->StringOr("pipeline", ""));
        if (const core::JsonValue* slots = gtasa->Find("materialSlots")) {
            for (const core::JsonValue& slot : slots->Items()) {
                extras.materialSlots.push_back(static_cast<int>(slot.AsNumber(-1.0)));
            }
        }
        if (const core::JsonValue* joints = gtasa->Find("usedJoints")) {
            for (const core::JsonValue& joint : joints->Items()) {
                extras.usedJoints.push_back(static_cast<int>(joint.AsNumber(-1.0)));
            }
        }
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
    extras.dualTexture = ParseDualTexture(gtasa->Find("dualTexture"));
    extras.bumpMap = ParseBumpMap(gtasa->Find("bumpMap"));
    const core::JsonValue* breakable = gtasa->Find("breakableColor");
    if (breakable && breakable->IsArray() && breakable->Items().size() == 3) {
        extras.hasBreakableColor = true;
        for (size_t c = 0; c < 3; ++c) {
            extras.breakableColor[c] = static_cast<float>(breakable->Items()[c].AsNumber(0.0));
        }
    }
    return extras;
}

bool IsUriReference(const std::string& reference) {
    return reference.find('/') != std::string::npos ||
           (reference.size() > 4 && reference.compare(reference.size() - 4, 4, ".png") == 0);
}

std::string TextureRefName(const std::string& reference) {
    return IsUriReference(reference) ? UriTextureName(reference) : StripBlenderSuffix(reference);
}

std::string UriTextureName(const std::string& uri) {
    const std::string path = vfs::DecodeUri(uri);
    std::string stem = path.substr(path.find_last_of("/\\") + 1);
    const size_t dot = stem.find_last_of('.');
    if (dot != std::string::npos) {
        stem.erase(dot);
    }
    return stem;
}

bool CheckFrameName(const std::string& name, std::string& error) {
    if (name.size() <= kMaxFrameName) {
        return true;
    }
    error = "frame name " + name + " has " + std::to_string(name.size()) +
            " characters; an engine frame name holds " + std::to_string(kMaxFrameName);
    return false;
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
