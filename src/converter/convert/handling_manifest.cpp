#include "converter/convert/handling_manifest.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iterator>

namespace convert {

namespace {

// Car line column positions after the ID (column E is absent in the file).
enum CarColumn : size_t {
    kMass = 0,
    kTurnMass = 1,
    kDrag = 2,
    kCentreOfMass = 3,
    kPercentSubmerged = 6,
    kTractionMultiplier = 7,
    kGears = 10,
    kDriveType = 14,
    kEngineType = 15,
    kBrakeDeceleration = 16,
    kBrakeBias = 17,
    kAbs = 18,
    kSteeringLock = 19,
    kSuspension = 20,
    kSeatOffset = 27,
    kDamageMultiplier = 28,
    kMonetaryValue = 29,
    kModelFlags = 30,
    kHandlingFlags = 31,
    kFrontLights = 32,
    kRearLights = 33,
    kAnimGroup = 34,
};

// One name per bit, lowest bit first; nullptr marks a bit with no name.
constexpr const char* kModelFlagNames[32] = {
    "isVan",          "isBus",          "isLow",         "isBig",
    "reverseBonnet",  "hangingBoot",    "tailgateBoot",  "noswingBoot",
    "noDoors",        "tandemSeats",    "sitInBoat",     "convertible",
    "noExhaust",      "doubleExhaust",  "no1fpsLookBehind", "forceDoorCheck",
    "axleFNotilt",    "axleFSolid",     "axleFMcpherson", "axleFReverse",
    "axleRNotilt",    "axleRSolid",     "axleRMcpherson", "axleRReverse",
    "isBike",         "isHeli",         "isPlane",       "isBoat",
    "bouncePanels",   "doubleRwheels",  "forceGroundClearance", "isHatchback",
};

constexpr const char* kHandlingFlagNames[32] = {
    "boost1g",        "boost2g",        "npcAntiRoll",   "npcNeutralHandl",
    "noHandbrake",    "steerRearwheels", "hbRearwheelSteer", "altSteerOpt",
    "wheelFNarrow2",  "wheelFNarrow",   "wheelFWide",    "wheelFWide2",
    "wheelRNarrow2",  "wheelRNarrow",   "wheelRWide",    "wheelRWide2",
    "hydraulicGeom",  "hydraulicInst",  "hydraulicNone", "nosInst",
    "offroadAbility", "offroadAbility2", "halogenLights", "procRearwheel1st",
    "useMaxspLimit",  "lowRider",       "streetRacer",   nullptr,
    "swingingChassis", nullptr,         nullptr,         nullptr,
};

constexpr const char* kLightShapes[] = {"long", "small", "big", "tall"};

constexpr const char* kSuspensionNames[] = {"forceLevel", "dampingLevel", "highSpeedComDamp",
                                            "upperLimit", "lowerLimit",   "frontRearBias",
                                            "antiDiveMultiplier"};

constexpr const char* kBoatNames[] = {"thrustY",      "thrustZ",      "thrustAppZ",
                                      "aqPlaneForce", "aqPlaneLimit", "aqPlaneOffset",
                                      "waveAudioMult"};

constexpr const char* kBikeNames[] = {
    "leanFwdCOM", "leanFwdForce", "leanBakCOM",  "leanBackForce", "maxLean",
    "fullAnimLean", "desLean",    "speedSteer",  "slipSteer",     "noPlayerCOMz",
    "wheelieAng", "stoppieAng",   "wheelieSteer", "wheelieStabMult", "stoppieStabMult"};

constexpr const char* kFlyingNames[] = {"thrust",   "thrustFallOff", "yaw",       "yawStab",
                                        "sideSlip", "roll",          "rollStab",  "pitch",
                                        "pitchStab", "formLift",     "attackLift", "gearUpR",
                                        "gearDownL", "windMult",     "moveResistance"};

double Number(const std::string& text) {
    return std::strtod(text.c_str(), nullptr);
}

bool WriteInteger(JsonWriter& json, const char* key, const std::string& text, std::string& error) {
    const double value = Number(text);
    if (value != std::floor(value)) {
        error = std::string("handling ") + key + " is not a whole number: " + text;
        return false;
    }
    json.IntField(key, static_cast<int64_t>(value));
    return true;
}

void WriteVector(JsonWriter& json, const char* key, const std::vector<std::string>& columns,
                 size_t first) {
    json.BeginArrayField(key);
    for (size_t i = first; i < first + 3; ++i) {
        json.Double(Number(columns[i]));
    }
    json.EndArray();
}

// The game reads the flag columns with sscanf %x, which keeps the low 32 bits
// of a longer number (TORNADO's model flags 400220000 are 0x220000).
uint32_t ParseFlags(const std::string& hex) {
    uint32_t bits = 0;
    for (const char c : hex) {
        const int digit = c >= '0' && c <= '9'   ? c - '0'
                          : c >= 'a' && c <= 'f' ? c - 'a' + 10
                          : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                   : -1;
        if (digit < 0) {
            break;
        }
        bits = (bits << 4) | static_cast<uint32_t>(digit);
    }
    return bits;
}

bool WriteFlags(JsonWriter& json, const char* key, const std::string& hex,
                const char* const (&names)[32], std::string& error) {
    const uint32_t bits = ParseFlags(hex);
    json.BeginArrayField(key);
    for (uint32_t bit = 0; bit < 32; ++bit) {
        if ((bits & (1u << bit)) == 0) {
            continue;
        }
        if (names[bit] == nullptr) {
            error = std::string("handling ") + key + " " + hex + " sets bit " +
                    std::to_string(bit) + ", which has no name";
            return false;
        }
        json.String(names[bit]);
    }
    json.EndArray();
    return true;
}

bool WriteChoice(JsonWriter& json, const char* key, const std::string& text,
                 const std::string& codes, const char* const* names, std::string& error) {
    const size_t found = text.size() == 1 ? codes.find(text[0]) : std::string::npos;
    if (found == std::string::npos) {
        error = std::string("handling ") + key + " has the unknown value " + text;
        return false;
    }
    json.StringField(key, names[found]);
    return true;
}

bool WriteTransmission(JsonWriter& json, const std::vector<std::string>& car, std::string& error) {
    static const char* const kDrive[] = {"front", "rear", "fourWheel"};
    static const char* const kEngine[] = {"petrol", "diesel", "electric"};
    json.BeginObjectField("transmission");
    const bool ok = WriteInteger(json, "gears", car[kGears], error);
    json.DoubleField("maxVelocity", Number(car[kGears + 1]));
    json.DoubleField("engineAcceleration", Number(car[kGears + 2]));
    json.DoubleField("engineInertia", Number(car[kGears + 3]));
    const bool choices =
        ok && WriteChoice(json, "driveType", car[kDriveType], "FR4", kDrive, error) &&
        WriteChoice(json, "engineType", car[kEngineType], "PDE", kEngine, error);
    json.EndObject();
    return choices;
}

bool WriteLights(JsonWriter& json, const std::vector<std::string>& car, std::string& error) {
    for (const size_t column : {kFrontLights, kRearLights}) {
        const long shape = std::strtol(car[column].c_str(), nullptr, 10);
        if (shape < 0 || shape > 3) {
            error = "handling light shape " + car[column] + " is not 0-3";
            return false;
        }
        json.StringField(column == kFrontLights ? "frontLights" : "rearLights",
                         kLightShapes[shape]);
    }
    return true;
}

bool WriteCarColumns(JsonWriter& json, const std::vector<std::string>& car, std::string& error) {
    json.DoubleField("mass", Number(car[kMass]));
    json.DoubleField("turnMass", Number(car[kTurnMass]));
    json.DoubleField("dragMultiplier", Number(car[kDrag]));
    WriteVector(json, "centreOfMass", car, kCentreOfMass);
    if (!WriteInteger(json, "percentSubmerged", car[kPercentSubmerged], error)) {
        return false;
    }
    json.DoubleField("tractionMultiplier", Number(car[kTractionMultiplier]));
    json.DoubleField("tractionLoss", Number(car[kTractionMultiplier + 1]));
    json.DoubleField("tractionBias", Number(car[kTractionMultiplier + 2]));
    if (!WriteTransmission(json, car, error)) {
        return false;
    }
    json.DoubleField("brakeDeceleration", Number(car[kBrakeDeceleration]));
    json.DoubleField("brakeBias", Number(car[kBrakeBias]));
    json.BoolField("abs", Number(car[kAbs]) != 0.0);
    json.DoubleField("steeringLock", Number(car[kSteeringLock]));
    json.BeginObjectField("suspension");
    for (size_t i = 0; i < std::size(kSuspensionNames); ++i) {
        json.DoubleField(kSuspensionNames[i], Number(car[kSuspension + i]));
    }
    json.EndObject();
    json.DoubleField("seatOffsetDistance", Number(car[kSeatOffset]));
    json.DoubleField("collisionDamageMultiplier", Number(car[kDamageMultiplier]));
    return WriteInteger(json, "monetaryValue", car[kMonetaryValue], error) &&
           WriteFlags(json, "modelFlags", car[kModelFlags], kModelFlagNames, error) &&
           WriteFlags(json, "handlingFlags", car[kHandlingFlags], kHandlingFlagNames, error) &&
           WriteLights(json, car, error) &&
           WriteInteger(json, "animGroup", car[kAnimGroup], error);
}

void WriteBoat(JsonWriter& json, const std::vector<std::string>& boat) {
    json.BeginObjectField("boat");
    for (size_t i = 0; i < std::size(kBoatNames); ++i) {
        json.DoubleField(kBoatNames[i], Number(boat[i]));
    }
    WriteVector(json, "moveResistance", boat, 7);
    WriteVector(json, "turnResistance", boat, 10);
    json.DoubleField("lookLRBehindCamHeight", Number(boat[13]));
    json.EndObject();
}

void WriteBike(JsonWriter& json, const std::vector<std::string>& bike) {
    json.BeginObjectField("bike");
    for (size_t i = 0; i < std::size(kBikeNames); ++i) {
        json.DoubleField(kBikeNames[i], Number(bike[i]));
    }
    json.EndObject();
}

void WriteFlying(JsonWriter& json, const std::vector<std::string>& flying) {
    json.BeginObjectField("flying");
    for (size_t i = 0; i < std::size(kFlyingNames); ++i) {
        json.DoubleField(kFlyingNames[i], Number(flying[i]));
    }
    WriteVector(json, "turnResistance", flying, 15);
    WriteVector(json, "speedResistance", flying, 18);
    json.EndObject();
}

}

bool WriteHandlingManifest(JsonWriter& json, const HandlingDefinition& handling,
                           std::string& error) {
    json.BeginObjectField("handling");
    json.StringField("legacyName", handling.id);
    if (!WriteCarColumns(json, handling.car, error)) {
        return false;
    }
    if (!handling.boat.empty()) {
        WriteBoat(json, handling.boat);
    }
    if (!handling.bike.empty()) {
        WriteBike(json, handling.bike);
    }
    if (!handling.flying.empty()) {
        WriteFlying(json, handling.flying);
    }
    json.EndObject();
    return true;
}

}
