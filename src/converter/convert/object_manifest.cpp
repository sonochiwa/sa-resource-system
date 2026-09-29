#include "converter/convert/object_manifest.h"

#include "converter/ascii_text.h"
#include "converter/convert/loose_textures.h"
#include "converter/json_writer.h"

#include <string>

namespace convert {

namespace {

constexpr int kFormatVersion = 1;
constexpr float kMinDrawDistance = 4.0f;
// veh_mods.ide: the vehicle upgrade parts (format.md 2.2).
constexpr const char* kUpgradeArea = "veh_mods";

struct NamedFlag {
    uint32_t bit;
    const char* name;
    // Read by SetBaseModelInfoFlags, so clump models read it too.
    bool base;
};

// SetAtomicModelInfoFlags and SetBaseModelInfoFlags (asset.schema.json objectFlag).
constexpr NamedFlag kFlags[] = {
    {0x1, "road", false},
    {0x4, "drawLast", true},
    {0x8, "additive", true},
    {0x40, "noZBufferWrite", true},
    {0x80, "dontReceiveShadows", true},
    {0x200, "glassType1", false},
    {0x400, "glassType2", false},
    {0x800, "garageDoor", false},
    {0x1000, "damageable", false},
    {0x2000, "tree", false},
    {0x4000, "palm", false},
    {0x8000, "doesNotCollideWithFlyer", false},
    {0x80000, "specialUnknown", false},
    {0x100000, "tag", false},
    {0x200000, "disableBackfaceCulling", true},
    {0x400000, "breakableStatue", false},
};

bool HasAnimationFile(const std::string& file) {
    return !file.empty() && ToLowerAscii(file) != "null";
}

void WriteAnimationBlock(JsonWriter& json, const ModelDefinition& definition) {
    if (HasAnimationFile(definition.animFile)) {
        json.StringField("animationBlock", definition.animFile);
    } else {
        json.NullField("animationBlock");
    }
}

void WriteFlags(JsonWriter& json, const std::vector<std::string>& names) {
    if (names.empty()) {
        return;
    }
    json.BeginArrayField("flags");
    for (const std::string& name : names) {
        json.String(name);
    }
    json.EndArray();
}

// The upgrade keys (format.md 7.4): slot, the linked part, wheel sets and
// the shop entry.
void WriteUpgrade(JsonWriter& json, const UpgradeInfo& upgrade) {
    json.StringField("slot", upgrade.slot);
    if (!upgrade.linked.empty()) {
        json.StringField("linkedUpgrade", "vehicles/upgrades/" + AssetSegment(upgrade.linked));
    }
    if (!upgrade.wheelSets.empty()) {
        json.BeginArrayField("wheelSets");
        for (const auto& [set, position] : upgrade.wheelSets) {
            json.BeginObject();
            json.IntField("set", set);
            json.IntField("position", position);
            json.EndObject();
        }
        json.EndArray();
    }
    if (!upgrade.priced) {
        return;
    }
    json.BeginObjectField("shop");
    json.IntField("price", upgrade.price);
    if (!upgrade.garages.empty()) {
        json.BeginArrayField("garages");
        for (const std::string& garage : upgrade.garages) {
            json.String(garage);
        }
        json.EndArray();
    }
    json.StringField("nameTag", upgrade.nameTag);
    json.EndObject();
}

}

bool IsUpgradePart(const ModelDefinition& definition) {
    return definition.area == kUpgradeArea && definition.kind == ObjectKind::Object &&
           !UpgradeSlotOf(definition.lower).empty();
}

const char* ObjectManifestType(const ModelDefinition& definition) {
    return IsUpgradePart(definition) ? "upgrade" : ObjectKindName(definition.kind);
}

std::string AssetSegment(const std::string& modelName) {
    std::string segment = modelName;
    for (char& c : segment) {
        const bool allowed = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                             (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        c = allowed ? c : '_';
    }
    return segment;
}

std::string ObjectAssetPath(const ModelDefinition& definition) {
    if (definition.kind == ObjectKind::Weapon) {
        return "weapons/" + AssetSegment(definition.name);
    }
    if (definition.area == kUpgradeArea) {
        return "vehicles/upgrades/" + AssetSegment(definition.name);
    }
    return "objects/" + definition.area + "/" + AssetSegment(definition.name);
}

std::vector<std::string> ObjectFlagNames(const ModelDefinition& definition, uint32_t flags,
                                         uint32_t& dropped) {
    const bool atomic = definition.kind == ObjectKind::Object ||
                        definition.kind == ObjectKind::TimedObject;
    std::vector<std::string> names;
    uint32_t known = 0;
    for (const NamedFlag& flag : kFlags) {
        if (!atomic && !flag.base) {
            continue;
        }
        known |= flag.bit;
        if ((flags & flag.bit) != 0) {
            names.push_back(flag.name);
        }
    }
    dropped = flags & ~known;
    return names;
}

std::string BuildObjectManifest(const ModelDefinition& definition, uint32_t flags,
                                const std::string& timePair, const std::string& lod,
                                const std::vector<const TextureImage*>& looseTextures,
                                const UpgradeInfo* upgrade, std::vector<std::string>& notes) {
    JsonWriter json;
    json.BeginObject();
    json.IntField("formatVersion", kFormatVersion);
    json.StringField("type", upgrade ? "upgrade" : ObjectKindName(definition.kind));
    json.IntField("legacyId", definition.id);
    json.StringField("textureDictionary", definition.txd);
    if (AssetSegment(definition.name) != definition.name) {
        json.StringField("modelName", definition.name);
    }
    if (definition.kind != ObjectKind::Clump) {
        // The IDE loaders read a draw distance below 4 as the mesh count of the
        // legacy form, so the registry rejects such values.
        float drawDistance = definition.drawDistance;
        if (drawDistance < kMinDrawDistance) {
            notes.push_back("draw distance " + std::to_string(drawDistance) +
                            " is below 4; written as 4");
            drawDistance = kMinDrawDistance;
        }
        json.FloatField("drawDistance", drawDistance);
    }
    if (definition.legacyForm) {
        notes.push_back("IDE line in the legacy mesh-count form; later draw distances dropped");
    }
    const bool hasFlags = definition.kind == ObjectKind::Object ||
                          definition.kind == ObjectKind::TimedObject ||
                          definition.kind == ObjectKind::AnimatedObject;
    if (hasFlags) {
        uint32_t dropped = 0;
        WriteFlags(json, ObjectFlagNames(definition, flags, dropped));
        if (dropped != 0) {
            notes.push_back("IDE flag bits " + FormatHex(dropped, 8) +
                            " have no reader for this model type or no name; dropped");
        }
    }
    if (definition.kind == ObjectKind::TimedObject) {
        json.IntField("timeOn", definition.timeOn);
        json.IntField("timeOff", definition.timeOff);
        if (!timePair.empty()) {
            json.StringField("timePair", timePair);
        }
    }
    if (definition.kind == ObjectKind::AnimatedObject || definition.kind == ObjectKind::Weapon) {
        WriteAnimationBlock(json, definition);
    }
    if (!lod.empty()) {
        json.StringField("lod", lod);
    }
    if (upgrade) {
        WriteUpgrade(json, *upgrade);
    }
    if (!looseTextures.empty()) {
        WriteLooseTextureSettings(json, looseTextures);
    }
    json.EndObject();
    return json.Text() + "\n";
}

}
