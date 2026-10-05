#include "converter/convert/vehicle_manifest.h"

#include "converter/ascii_text.h"
#include "converter/convert/carmods_file.h"
#include "converter/convert/handling_manifest.h"
#include "converter/convert/loose_textures.h"
#include "converter/json_writer.h"

#include <utility>

namespace convert {

namespace {

constexpr uint32_t kNoExtra = 0xF;
constexpr const char* kUpgradePathPrefix = "vehicles/upgrades/";
// CVehicleModelInfo::m_anUpgrades holds 18 entries.
constexpr size_t kGameUpgradeList = 18;
// carcols.dat colour indices are bytes; the palette holds 128 of them and
// the engine reads eight combinations, but the format keeps them all.
constexpr int kMaxColourIndex = 0xFF;

struct ClassMapping {
    const char* ide;
    const char* manifest;
};

constexpr ClassMapping kVehicleClasses[] = {
    {"normal", "normal"},       {"poorfamily", "poorFamily"},   {"richfamily", "richFamily"},
    {"executive", "executive"}, {"worker", "worker"},           {"big", "big"},
    {"taxi", "taxi"},           {"moped", "moped"},             {"motorbike", "motorbike"},
    {"leisureboat", "leisureBoat"}, {"workerboat", "workerBoat"}, {"bicycle", "bicycle"},
    {"ignore", "ignore"},
};

constexpr const char* kRuleNames[] = {"always", "onlyWhenRaining", "maybeHide", "fullRandom"};

bool WriteVehicleClass(JsonWriter& json, const std::string& ideClass, std::string& error) {
    for (const ClassMapping& mapping : kVehicleClasses) {
        if (ideClass == mapping.ide) {
            json.StringField("vehicleClass", mapping.manifest);
            return true;
        }
    }
    error = "unknown vehicle class " + ideClass;
    return false;
}

// The vehicles.ide flag column as the raw integer (format.md 14.1).
void WriteFlags(JsonWriter& json, uint32_t flags) {
    json.UIntField("legacyFlags", flags);
}

// Rule A is bits 12-15 with its extras in bits 0-11, rule B bits 28-31 with
// extras in bits 16-27; each extra nibble is the zero-based extra, F for none.
bool WriteExtraRules(JsonWriter& json, uint32_t rules, std::string& error) {
    const uint32_t ruleA = (rules >> 12) & 0xF;
    const uint32_t ruleB = (rules >> 28) & 0xF;
    if ((ruleA == 0 && ruleB != 0) || ruleA > 4 || ruleB > 4) {
        error = "comprules " + FormatHex(rules, 8) + " cannot be written as extraRules";
        return false;
    }
    json.BeginArrayField("extraRules");
    for (const uint32_t shift : {0u, 16u}) {
        const uint32_t rule = (rules >> (shift + 12)) & 0xF;
        if (rule == 0) {
            continue;
        }
        json.BeginObject();
        json.StringField("rule", kRuleNames[rule - 1]);
        json.BeginArrayField("extras");
        for (uint32_t nibble = 0; nibble < 3; ++nibble) {
            const uint32_t extra = (rules >> (shift + nibble * 4)) & 0xF;
            if (extra != kNoExtra) {
                json.UInt(extra + 1);
            }
        }
        json.EndArray();
        json.EndObject();
    }
    json.EndArray();
    return true;
}

bool WriteWheels(JsonWriter& json, const VehicleDefinition& vehicle,
                 vehicle::VehicleClass vehicleClass,
                 std::string& error) {
    if (!vehicle.hasWheelColumns && !vehicle.hasUpgradeClass) {
        return true;
    }
    const bool bike = vehicleClass == vehicle::VehicleClass::kBike ||
                      vehicleClass == vehicle::VehicleClass::kBmx;
    json.BeginObjectField("wheels");
    if (vehicle.hasWheelColumns) {
        if (bike) {
            json.DoubleField("bikeSteerAngle", vehicle.wheelModel);
        } else if (vehicle.wheelModel == -1) {
            json.NullField("model");
        } else {
            error = "wheel model ID " + std::to_string(vehicle.wheelModel) +
                    " needs a veh_mods.ide lookup, which is not implemented";
            return false;
        }
        json.DoubleField("scaleFront", vehicle.wheelScaleFront);
        json.DoubleField("scaleRear", vehicle.wheelScaleRear);
    }
    if (vehicle.hasUpgradeClass) {
        json.IntField("upgradeClass", vehicle.upgradeClass);
    }
    json.EndObject();
    return true;
}

// Every combination is kept; the loader uses the first eight. An index
// outside 0-255 is written as the byte the engine keeps of it:
// CVehicleModelInfo::LoadVehicleColours (0x5B6890) reads it with %d and
// stores it in a uint8 array.
std::vector<std::vector<int>> UsableColors(const VehicleDefinition& vehicle,
                                           std::vector<std::string>& notes) {
    std::vector<std::vector<int>> colors;
    for (std::vector<int> combination : vehicle.colors) {
        for (int& colour : combination) {
            if (colour < 0 || colour > kMaxColourIndex) {
                notes.push_back("carcols.dat colour index " + std::to_string(colour) +
                                " written as the byte the engine stores, " +
                                std::to_string(colour & kMaxColourIndex));
                colour &= kMaxColourIndex;
            }
        }
        colors.push_back(std::move(combination));
    }
    return colors;
}

void WriteColorsAndUpgrades(JsonWriter& json, const VehicleDefinition& vehicle,
                            std::vector<std::string>& notes) {
    const std::vector<std::vector<int>> colors = UsableColors(vehicle, notes);
    if (!colors.empty()) {
        json.BeginArrayField("colors");
        for (const std::vector<int>& combination : colors) {
            json.BeginArray();
            for (int colour : combination) {
                json.Int(colour);
            }
            json.EndArray();
        }
        json.EndArray();
    }
    if (vehicle.upgrades.empty()) {
        return;
    }
    bool exact = true;
    const std::vector<std::string> parts = AssetUpgradeList(vehicle.upgrades, exact);
    std::string list;
    for (const std::string& entry : vehicle.upgrades) {
        list += (list.empty() ? "" : ", ") + entry;
    }
    if (!exact) {
        notes.push_back("carmods.dat leaves the vehicle the upgrade list " + list +
                        " (a later mods line overwrites an earlier one from its start); the "
                        "loader takes hydralics and stereo once, after the other parts");
    }
    if (vehicle.upgrades.size() > kGameUpgradeList) {
        notes.push_back("carmods.dat writes " + std::to_string(vehicle.upgrades.size()) +
                        " upgrade entries, past the game's 18; the loader leaves out the "
                        "parts past 16 and validate reports them");
    }
    json.BeginArrayField("upgrades");
    for (const std::string& upgrade : parts) {
        json.String(kUpgradePathPrefix + upgrade);
    }
    json.EndArray();
}

}

bool BuildVehicleManifest(const VehicleDefinition& vehicle, const HandlingDefinition& handling,
                          vehicle::VehicleClass vehicleClass,
                          const std::vector<const TextureImage*>& looseTextures, std::string& text,
                          std::vector<std::string>& notes, std::string& error) {
    JsonWriter json;
    json.BeginObject();
    json.UIntField("formatVersion", 1);
    json.StringField("type", "vehicle");
    json.IntField("legacyId", vehicle.id);
    json.StringField("vehicleType", vehicle::ManifestName(vehicleClass));
    json.StringField("gameName", vehicle.gameName);
    if (ToLowerAscii(vehicle.anims) == "null") {
        json.NullField("animationBlock");
    } else {
        json.StringField("animationBlock", vehicle.anims);
    }
    if (!WriteVehicleClass(json, vehicle.vehicleClass, error)) {
        return false;
    }
    json.IntField("frequency", vehicle.frequency);
    WriteFlags(json, vehicle.flags);
    if (!WriteExtraRules(json, vehicle.compRules, error) ||
        !WriteWheels(json, vehicle, vehicleClass, error)) {
        return false;
    }
    WriteColorsAndUpgrades(json, vehicle, notes);
    if (!WriteHandlingManifest(json, handling, error)) {
        return false;
    }
    WriteLooseTextureSettings(json, looseTextures);
    json.EndObject();
    text = json.Text();
    return true;
}

}
