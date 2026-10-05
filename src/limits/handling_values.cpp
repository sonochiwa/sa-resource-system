#include "limits/handling_values.h"

#include <cmath>
#include <cstdint>
#include <iterator>

namespace limits {
namespace {

// One name per bit, lowest bit first (gtasa-extras.schema.json modelFlag and
// handlingFlag); nullptr marks a bit without a name.
constexpr const char* kModelFlagNames[32] = {
    "isVan",          "isBus",          "isLow",          "isBig",
    "reverseBonnet",  "hangingBoot",    "tailgateBoot",   "noswingBoot",
    "noDoors",        "tandemSeats",    "sitInBoat",      "convertible",
    "noExhaust",      "doubleExhaust",  "no1fpsLookBehind", "forceDoorCheck",
    "axleFNotilt",    "axleFSolid",     "axleFMcpherson", "axleFReverse",
    "axleRNotilt",    "axleRSolid",     "axleRMcpherson", "axleRReverse",
    "isBike",         "isHeli",         "isPlane",        "isBoat",
    "bouncePanels",   "doubleRwheels",  "forceGroundClearance", "isHatchback",
};

constexpr const char* kHandlingFlagNames[32] = {
    "boost1g",        "boost2g",        "npcAntiRoll",    "npcNeutralHandl",
    "noHandbrake",    "steerRearwheels", "hbRearwheelSteer", "altSteerOpt",
    "wheelFNarrow2",  "wheelFNarrow",   "wheelFWide",     "wheelFWide2",
    "wheelRNarrow2",  "wheelRNarrow",   "wheelRWide",     "wheelRWide2",
    "hydraulicGeom",  "hydraulicInst",  "hydraulicNone",  "nosInst",
    "offroadAbility", "offroadAbility2", "halogenLights", "procRearwheel1st",
    "useMaxspLimit",  "lowRider",       "streetRacer",    nullptr,
    "swingingChassis", nullptr,         nullptr,          nullptr,
};

// The line parser scales column O by this before the unit conversion.
constexpr double kEngineAccelerationScale = 0.4;

constexpr const char* kLightShapes[] = {"long", "small", "big", "tall"};
constexpr const char* kDriveTypes[] = {"front", "rear", "fourWheel"};
constexpr char kDriveCodes[] = {'F', 'R', '4'};
constexpr const char* kEngineTypes[] = {"petrol", "diesel", "electric"};
constexpr char kEngineCodes[] = {'P', 'D', 'E'};

constexpr const char* kSuspensionNames[] = {"forceLevel", "dampingLevel", "highSpeedComDamp",
                                            "upperLimit", "lowerLimit",   "frontRearBias",
                                            "antiDiveMultiplier"};

// The keys of the car line; any of them present means the data carries it.
constexpr const char* kCarKeys[] = {
    "mass",         "turnMass",           "dragMultiplier",    "centreOfMass",
    "percentSubmerged", "tractionMultiplier", "tractionLoss",  "tractionBias",
    "transmission", "brakeDeceleration",  "brakeBias",         "abs",
    "steeringLock", "suspension",         "seatOffsetDistance", "collisionDamageMultiplier",
    "monetaryValue", "frontLights",       "rearLights",        "animGroup",
};

constexpr const char* kBikeNames[] = {
    "leanFwdCOM", "leanFwdForce", "leanBakCOM",   "leanBackForce",   "maxLean",
    "fullAnimLean", "desLean",    "speedSteer",   "slipSteer",       "noPlayerCOMz",
    "wheelieAng", "stoppieAng",   "wheelieSteer", "wheelieStabMult", "stoppieStabMult"};

constexpr const char* kFlyingNames[] = {"thrust",    "thrustFallOff", "yaw",        "yawStab",
                                        "sideSlip",  "roll",          "rollStab",   "pitch",
                                        "pitchStab", "formLift",      "attackLift", "gearUpR",
                                        "gearDownL", "windMult",      "moveResistance"};
constexpr size_t kFlyingTurnResistance = 15;
constexpr size_t kFlyingSpeedResistance = 18;

constexpr const char* kBoatNames[] = {"thrustY",      "thrustZ",      "thrustAppZ",
                                      "aqPlaneForce", "aqPlaneLimit", "aqPlaneOffset",
                                      "waveAudioMult"};

// Reads members of one object and remembers the first one that is missing
// or has an unusable value.
class Reader {
public:
    Reader(const core::JsonValue& object, const char* prefix) : object_(object), prefix_(prefix) {}

    double Number(const char* key) {
        const core::JsonValue* value = object_.Find(key);
        if (!value || !value->IsNumber()) {
            Fail(key);
            return 0.0;
        }
        return value->AsNumber(0.0);
    }

    float Float(const char* key) { return static_cast<float>(Number(key)); }

    int64_t Integer(const char* key, int64_t minimum, int64_t maximum) {
        const core::JsonValue* value = object_.Find(key);
        const double number = value ? value->AsNumber(-1.0) : -1.0;
        if (!value || !value->IsNumber() || std::floor(number) != number || number < minimum ||
            number > maximum) {
            Fail(key);
            return minimum;
        }
        return static_cast<int64_t>(number);
    }

    bool Bool(const char* key) {
        const core::JsonValue* value = object_.Find(key);
        if (!value || !value->IsBool()) {
            Fail(key);
            return false;
        }
        return value->AsBool(false);
    }

    void Vector(const char* key, float* out) {
        const core::JsonValue* value = object_.Find(key);
        if (!value || !value->IsArray() || value->Items().size() != 3) {
            Fail(key);
            return;
        }
        for (size_t i = 0; i < 3; ++i) {
            if (!value->Items()[i].IsNumber()) {
                Fail(key);
                return;
            }
            out[i] = static_cast<float>(value->Items()[i].AsNumber(0.0));
        }
    }

    template <size_t N>
    size_t Choice(const char* key, const char* const (&names)[N]) {
        const std::string text = object_.StringOr(key, "");
        for (size_t i = 0; i < N; ++i) {
            if (text == names[i]) {
                return i;
            }
        }
        Fail(key);
        return 0;
    }

    // An absent flag list means no flags, as in the schema.
    uint32_t Flags(const char* key, const char* const (&names)[32]) {
        const core::JsonValue* list = object_.Find(key);
        if (!list) {
            return 0;
        }
        uint32_t bits = 0;
        for (const core::JsonValue& item : list->Items()) {
            const std::string name = item.AsString("");
            uint32_t bit = 0;
            while (bit < 32 && !(names[bit] && name == names[bit])) {
                ++bit;
            }
            if (bit == 32) {
                Fail(key);
                return 0;
            }
            bits |= 1u << bit;
        }
        return bits;
    }

    Reader Child(const char* key, const char* prefix) {
        const core::JsonValue* child = object_.Find(key);
        if (!child || !child->IsObject()) {
            Fail(key);
            return Reader(empty_, prefix);
        }
        return Reader(*child, prefix);
    }

    // Takes over a child reader's first failure.
    void Merge(const Reader& child) {
        if (error_.empty()) {
            error_ = child.error_;
        }
    }

    const std::string& Error() const { return error_; }

private:
    void Fail(const char* key) {
        if (error_.empty()) {
            error_ = std::string("handling ") + prefix_ + key + " is missing or invalid";
        }
    }

    static inline const core::JsonValue empty_{};
    const core::JsonValue& object_;
    const char* prefix_;
    std::string error_;
};

HandlingValues Finish(const Reader& reader, std::string& error) {
    if (reader.Error().empty()) {
        return HandlingValues::kComplete;
    }
    error = reader.Error();
    return HandlingValues::kIncomplete;
}

// cTransmission::InitGearRatios (0x6D0460), which ConvertDataToGameUnits
// calls, divides the top speed by the gear count and fills gears 1..count
// of a six-entry table whose entry 0 is reverse: 1 to 5 forward gears.
constexpr int64_t kMinGears = 1;
constexpr int64_t kMaxGears = 5;

void ReadTransmission(Reader& handling, game::HandlingRecord& record) {
    Reader transmission = handling.Child("transmission", "transmission.");
    record.gearCount =
        static_cast<uint8_t>(transmission.Integer("gears", kMinGears, kMaxGears));
    record.maxVelocity = transmission.Float("maxVelocity");
    record.engineAcceleration =
        static_cast<float>(transmission.Number("engineAcceleration") * kEngineAccelerationScale);
    record.engineInertia = transmission.Float("engineInertia");
    record.driveType = static_cast<uint8_t>(kDriveCodes[transmission.Choice("driveType",
                                                                            kDriveTypes)]);
    record.engineType = static_cast<uint8_t>(kEngineCodes[transmission.Choice("engineType",
                                                                              kEngineTypes)]);
    handling.Merge(transmission);
}

void ReadSuspension(Reader& handling, game::HandlingRecord& record) {
    Reader suspension = handling.Child("suspension", "suspension.");
    for (size_t i = 0; i < std::size(kSuspensionNames); ++i) {
        record.suspension[i] = suspension.Float(kSuspensionNames[i]);
    }
    handling.Merge(suspension);
}

}  // namespace

HandlingValues ReadCarHandling(const core::JsonValue& handling, game::HandlingRecord& record,
                               std::string& error) {
    bool any = false;
    for (const char* key : kCarKeys) {
        any = any || handling.Find(key) != nullptr;
    }
    if (!any) {
        return HandlingValues::kAbsent;
    }
    record = {};
    Reader reader(handling, "");
    record.mass = reader.Float("mass");
    record.turnMass = reader.Float("turnMass");
    record.dragMultiplier = reader.Float("dragMultiplier");
    reader.Vector("centreOfMass", record.centreOfMass);
    record.percentSubmerged = static_cast<uint8_t>(reader.Integer("percentSubmerged", 0, 255));
    record.tractionMultiplier = reader.Float("tractionMultiplier");
    record.tractionLoss = reader.Float("tractionLoss");
    record.tractionBias = reader.Float("tractionBias");
    ReadTransmission(reader, record);
    record.brakeDeceleration = reader.Float("brakeDeceleration");
    record.brakeBias = reader.Float("brakeBias");
    record.abs = reader.Bool("abs") ? 1 : 0;
    record.steeringLock = reader.Float("steeringLock");
    ReadSuspension(reader, record);
    record.seatOffsetDistance = reader.Float("seatOffsetDistance");
    record.collisionDamageMultiplier = reader.Float("collisionDamageMultiplier");
    record.monetaryValue = static_cast<uint32_t>(reader.Integer("monetaryValue", 0, UINT32_MAX));
    record.modelFlags = reader.Flags("modelFlags", kModelFlagNames);
    record.handlingFlags = reader.Flags("handlingFlags", kHandlingFlagNames);
    // cHandlingDataMgr::LoadHandlingData copies the flags it read into the
    // transmission data (mov [ebp+78h],edx at 0x5BE400).
    record.transmissionFlags = record.handlingFlags;
    record.frontLights = static_cast<uint8_t>(reader.Choice("frontLights", kLightShapes));
    record.rearLights = static_cast<uint8_t>(reader.Choice("rearLights", kLightShapes));
    record.animGroup = static_cast<uint8_t>(reader.Integer("animGroup", 0, 255));
    return Finish(reader, error);
}

HandlingValues ReadBikeHandling(const core::JsonValue& handling,
                                game::BikeHandlingRecord& record, std::string& error) {
    const core::JsonValue* bike = handling.Find("bike");
    if (!bike) {
        return HandlingValues::kAbsent;
    }
    record = {};
    Reader reader(*bike, "bike.");
    for (size_t i = 0; i < std::size(kBikeNames); ++i) {
        record.values[i] = reader.Float(kBikeNames[i]);
    }
    return Finish(reader, error);
}

HandlingValues ReadFlyingHandling(const core::JsonValue& handling,
                                  game::FlyingHandlingRecord& record, std::string& error) {
    const core::JsonValue* flying = handling.Find("flying");
    if (!flying) {
        return HandlingValues::kAbsent;
    }
    record = {};
    Reader reader(*flying, "flying.");
    for (size_t i = 0; i < std::size(kFlyingNames); ++i) {
        record.values[i] = reader.Float(kFlyingNames[i]);
    }
    reader.Vector("turnResistance", record.values + kFlyingTurnResistance);
    reader.Vector("speedResistance", record.values + kFlyingSpeedResistance);
    return Finish(reader, error);
}

HandlingValues ReadBoatHandling(const core::JsonValue& handling,
                                game::BoatHandlingRecord& record, std::string& error) {
    const core::JsonValue* boat = handling.Find("boat");
    if (!boat) {
        return HandlingValues::kAbsent;
    }
    record = {};
    Reader reader(*boat, "boat.");
    for (size_t i = 0; i < std::size(kBoatNames); ++i) {
        record.values[i] = reader.Float(kBoatNames[i]);
    }
    reader.Vector("moveResistance", record.moveResistance);
    reader.Vector("turnResistance", record.turnResistance);
    record.lookLRBehindCamHeight = reader.Float("lookLRBehindCamHeight");
    return Finish(reader, error);
}

}  // namespace limits
