#include "converter/convert/vehicle_manifest.h"

#include "converter/ascii_text.h"
#include "converter/convert/handling_manifest.h"
#include "converter/json_writer.h"

#include <algorithm>
#include <set>

namespace convert {

namespace {

constexpr uint32_t kFlagStreamOutAfterOne = 0x1;
constexpr uint32_t kNoExtra = 0xF;
constexpr const char* kUpgradePathPrefix = "vehicles/upgrades/";
constexpr int kPaletteSize = 128;
constexpr size_t kMaxColorCombinations = 8;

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

// Only 0x1 has a name; the engine stores the rest in CVehicleModelInfo::m_nFlags
// and never reads them (0x2 is marked "used by code internally").
void WriteFlags(JsonWriter& json, uint32_t flags, std::vector<std::string>& notes) {
    if ((flags & ~kFlagStreamOutAfterOne) != 0) {
        notes.push_back("vehicles.ide flag bits " + FormatHex(flags & ~kFlagStreamOutAfterOne, 2) +
                        " have no manifest field and no engine reader; dropped");
    }
    json.BeginArrayField("flags");
    if ((flags & kFlagStreamOutAfterOne) != 0) {
        json.String("streamOutAfterOneGenerated");
    }
    json.EndArray();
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

bool WriteWheels(JsonWriter& json, const VehicleDefinition& vehicle, VehicleClass vehicleClass,
                 std::string& error) {
    if (!vehicle.hasWheelColumns && !vehicle.hasUpgradeClass) {
        return true;
    }
    const bool bike = vehicleClass == VehicleClass::Bike || vehicleClass == VehicleClass::Bmx;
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

// CVehicleModelInfo::LoadVehicleColours reads at most eight combinations, and
// the colour table holds 128 entries.
std::vector<std::vector<int>> UsableColors(const VehicleDefinition& vehicle,
                                           std::vector<std::string>& notes) {
    std::vector<std::vector<int>> colors;
    for (const std::vector<int>& combination : vehicle.colors) {
        const bool inTable = std::all_of(combination.begin(), combination.end(), [](int colour) {
            return colour >= 0 && colour < kPaletteSize;
        });
        if (!inTable) {
            notes.push_back("carcols.dat colour combination outside the 128-entry palette dropped");
        } else if (colors.size() == kMaxColorCombinations) {
            notes.push_back("carcols.dat colour combination beyond the eighth dropped; "
                            "the engine reads eight");
        } else {
            colors.push_back(combination);
        }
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
    if (!vehicle.upgrades.empty()) {
        std::set<std::string> written;
        json.BeginArrayField("upgrades");
        for (const std::string& upgrade : vehicle.upgrades) {
            if (written.insert(ToLowerAscii(upgrade)).second) {
                json.String(kUpgradePathPrefix + upgrade);
            } else {
                notes.push_back("carmods.dat lists " + upgrade + " twice; written once");
            }
        }
        json.EndArray();
    }
}

}

bool BuildVehicleManifest(const VehicleDefinition& vehicle, const HandlingDefinition& handling,
                          VehicleClass vehicleClass, std::string& text,
                          std::vector<std::string>& notes, std::string& error) {
    JsonWriter json;
    json.BeginObject();
    json.UIntField("formatVersion", 1);
    json.StringField("type", "vehicle");
    json.IntField("legacyId", vehicle.id);
    json.StringField("vehicleType", ManifestVehicleType(vehicleClass));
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
    WriteFlags(json, vehicle.flags, notes);
    if (!WriteExtraRules(json, vehicle.compRules, error) ||
        !WriteWheels(json, vehicle, vehicleClass, error)) {
        return false;
    }
    WriteColorsAndUpgrades(json, vehicle, notes);
    if (!WriteHandlingManifest(json, handling, error)) {
        return false;
    }
    json.EndObject();
    text = json.Text();
    return true;
}

}
