#include "registry/vehicle_ide_line.h"

#include "registry/ide_columns.h"

#include <cstdio>
#include <iterator>

namespace registry {
namespace {

struct TypeToken {
    const char* manifest;
    const char* ide;
};

constexpr TypeToken kVehicleTypes[] = {
    {"automobile", "car"}, {"monsterTruck", "mtruck"}, {"quad", "quad"},
    {"heli", "heli"},      {"plane", "plane"},         {"boat", "boat"},
    {"train", "train"},    {"rcHeli", "f_heli"},       {"rcPlane", "f_plane"},
    {"bike", "bike"},      {"bmx", "bmx"},             {"trailer", "trailer"},
};

constexpr const char* kVehicleClasses[] = {
    "normal", "poorFamily", "richFamily", "executive", "worker",     "big",     "taxi",
    "moped",  "motorbike",  "leisureBoat", "workerBoat", "bicycle", "ignore",
};

// extraRules values 1-4 (vehicles.ide comprules nibble).
constexpr const char* kRuleNames[] = {"always", "onlyWhenRaining", "maybeHide", "fullRandom"};
constexpr uint32_t kNoExtra = 0xF;
constexpr size_t kExtrasPerRule = 3;
// The engine's handling name table (VehicleNames[210][14]) holds 13
// characters and the terminator; a longer name matches no line.
constexpr size_t kMaxHandlingName = 13;
// CVehicleModelInfo::m_szGameName holds 7 characters and the terminator.
constexpr size_t kMaxGameName = 7;

std::string LowerAscii(std::string text) {
    for (char& c : text) {
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return text;
}

bool TypeColumn(const core::JsonValue& manifest, std::string& column, bool& bike,
                std::string& error) {
    const std::string type = manifest.StringOr("vehicleType", "");
    for (const TypeToken& token : kVehicleTypes) {
        if (type == token.manifest) {
            column = token.ide;
            bike = type == "bike" || type == "bmx";
            return true;
        }
    }
    error = "unknown vehicleType " + type;
    return false;
}

// Rule A lives in bits 12-15 with its extras in bits 0-11, rule B in bits
// 28-31 with its extras in bits 16-27; each extra nibble is the zero-based
// extra index, F for none.
bool CompRules(const core::JsonValue& manifest, uint32_t& rules, std::string& error) {
    rules = 0;
    const core::JsonValue* list = manifest.Find("extraRules");
    if (!list) {
        return true;
    }
    if (list->Items().size() > 2) {
        error = "more than two extraRules";
        return false;
    }
    uint32_t shift = 0;
    for (const core::JsonValue& item : list->Items()) {
        const int rule = IndexOfName(item.StringOr("rule", ""), kRuleNames, std::size(kRuleNames));
        const core::JsonValue* extras = item.Find("extras");
        if (rule < 0 || (extras && extras->Items().size() > kExtrasPerRule)) {
            error = "unusable extraRules entry";
            return false;
        }
        uint32_t half = static_cast<uint32_t>(rule + 1) << 12;
        for (size_t i = 0; i < kExtrasPerRule; ++i) {
            const bool present = extras && i < extras->Items().size();
            const uint32_t extra =
                present ? static_cast<uint32_t>(extras->Items()[i].AsNumber(1.0)) - 1 : kNoExtra;
            half |= (extra & 0xF) << (i * 4);
        }
        rules |= half << shift;
        shift += 16;
    }
    return true;
}

// Columns 12-15: wheel model (bike steer angle for bikes), wheel scales and
// the wheel upgrade class, with the parser's defaults when absent.
bool WheelColumns(const core::JsonValue& manifest, bool bike, const IdLookup& lookup,
                  std::string& columns, std::string& error) {
    const core::JsonValue empty;
    const core::JsonValue* wheels = manifest.Find("wheels");
    const core::JsonValue& source = wheels ? *wheels : empty;
    std::string first = "-1";
    if (bike) {
        first = std::to_string(static_cast<int>(source.NumberOr("bikeSteerAngle", -1.0)));
    } else if (const core::JsonValue* model = source.Find("model"); model && model->IsString()) {
        const int32_t id = lookup(model->AsString(""));
        if (id < 0) {
            error = "wheels.model " + model->AsString("") + " is not a known asset";
            return false;
        }
        first = std::to_string(id);
    }
    columns = first + " " + FormatNumber(source.NumberOr("scaleFront", 0.7)) + " " +
              FormatNumber(source.NumberOr("scaleRear", 0.7)) + " " +
              std::to_string(static_cast<int>(source.NumberOr("upgradeClass", -1.0)));
    return true;
}

}  // namespace

bool BuildVehicleTail(const core::JsonValue& manifest, const IdLookup& lookup, std::string& tail,
                      std::string& error) {
    std::string type;
    bool bike = false;
    std::string gameName;
    std::string vehicleClass;
    double frequency = 0.0;
    const core::JsonValue* handling = manifest.Find("handling");
    // A new vehicle may omit legacyName; the registry then names a line for
    // the IDE column (registry/handling_plan.h).
    std::string handlingName = handling ? handling->StringOr("legacyName", "") : "";
    if (!TypeColumn(manifest, type, bike, error) ||
        !RequireString(manifest, "gameName", gameName, error) ||
        !RequireString(manifest, "vehicleClass", vehicleClass, error) ||
        !RequireNumber(manifest, "frequency", frequency, error)) {
        return false;
    }
    if (!handling || !handling->IsObject() || handlingName.size() > kMaxHandlingName) {
        error = "handling is missing or its legacyName is longer than 13 characters";
        return false;
    }
    if (IndexOfName(vehicleClass, kVehicleClasses, std::size(kVehicleClasses)) < 0) {
        error = "unknown vehicleClass " + vehicleClass;
        return false;
    }
    std::string gameColumn;
    if (!IdeGameName(gameName, gameColumn, error)) {
        return false;
    }
    uint32_t rules = 0;
    std::string wheels;
    if (!CompRules(manifest, rules, error) ||
        !WheelColumns(manifest, bike, lookup, wheels, error)) {
        return false;
    }
    if (handlingName.empty()) {
        handlingName = kNoHandlingName;
    }
    char ruleText[16];
    std::snprintf(ruleText, sizeof(ruleText), "%x", rules);
    tail = type + " " + handlingName + " " + gameColumn + " " +
           AnimationBlockColumn(manifest, "animationBlock") + " " + LowerAscii(vehicleClass) +
           " " + std::to_string(static_cast<int>(frequency)) + " " +
           std::to_string(static_cast<uint32_t>(manifest.NumberOr("legacyFlags", 0.0))) + " " +
           ruleText + " " + wheels;
    return true;
}

bool IdeGameName(const std::string& gameName, std::string& column, std::string& error) {
    if (gameName.empty() || gameName.size() > kMaxGameName) {
        error = "gameName must have 1-7 characters";
        return false;
    }
    column = gameName;
    for (char& c : column) {
        if (static_cast<unsigned char>(c) < ' ' || c == ',') {
            error = "gameName holds a comma or control character, which the IDE line cannot "
                    "carry";
            return false;
        }
        c = c == ' ' ? '_' : c;
    }
    return true;
}

}  // namespace registry
