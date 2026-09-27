#pragma once

#include <cstddef>
#include <cstdint>

// The handling records of cHandlingDataMgr as the 1.0 US executable lays them
// out (tHandlingData, tBikeHandlingData, tFlyingHandlingData,
// tBoatHandlingData).
namespace game {

struct TransmissionGear {
    float maxVelocity;
    float changeUpVelocity;
    float changeDownVelocity;
};

struct HandlingRecord {
    int32_t id;
    float mass;
    float massReciprocal;
    float turnMass;
    float dragMultiplier;
    float centreOfMass[3];
    uint8_t percentSubmerged;
    uint8_t padding21[3];
    float buoyancyConstant;
    float tractionMultiplier;
    TransmissionGear gears[6];
    uint8_t driveType;
    uint8_t engineType;
    uint8_t gearCount;
    uint8_t padding77;
    uint32_t transmissionFlags;
    float engineAcceleration;
    float engineInertia;
    float maxVelocity;
    float maxFlatVelocity;
    float maxReverseVelocity;
    float velocity;
    float brakeDeceleration;
    float brakeBias;
    uint8_t abs;
    uint8_t padding9D[3];
    float steeringLock;
    float tractionLoss;
    float tractionBias;
    float suspension[7];
    float collisionDamageMultiplier;
    uint32_t modelFlags;
    uint32_t handlingFlags;
    float seatOffsetDistance;
    uint32_t monetaryValue;
    uint8_t frontLights;
    uint8_t rearLights;
    uint8_t animGroup;
    uint8_t paddingDF;
};
static_assert(sizeof(HandlingRecord) == 0xE0);
static_assert(offsetof(HandlingRecord, percentSubmerged) == 0x20);
static_assert(offsetof(HandlingRecord, driveType) == 0x74);
static_assert(offsetof(HandlingRecord, transmissionFlags) == 0x78);
static_assert(offsetof(HandlingRecord, engineAcceleration) == 0x7C);
static_assert(offsetof(HandlingRecord, maxVelocity) == 0x84);
static_assert(offsetof(HandlingRecord, brakeDeceleration) == 0x94);
static_assert(offsetof(HandlingRecord, abs) == 0x9C);
static_assert(offsetof(HandlingRecord, suspension) == 0xAC);
static_assert(offsetof(HandlingRecord, modelFlags) == 0xCC);
static_assert(offsetof(HandlingRecord, handlingFlags) == 0xD0);
static_assert(offsetof(HandlingRecord, monetaryValue) == 0xD8);
static_assert(offsetof(HandlingRecord, animGroup) == 0xDE);

// Padding bytes the game never writes; they are skipped when records are
// compared.
inline constexpr size_t kHandlingPadding[][2] = {
    {offsetof(HandlingRecord, padding21), 3}, {offsetof(HandlingRecord, padding77), 1},
    {offsetof(HandlingRecord, padding9D), 3}, {offsetof(HandlingRecord, paddingDF), 1}};

// handling.cfg '!' line, columns B-P in file order.
struct BikeHandlingRecord {
    int32_t id;
    float values[15];
};
static_assert(sizeof(BikeHandlingRecord) == 0x40);

// handling.cfg '$' line, columns B-V in file order.
struct FlyingHandlingRecord {
    int32_t id;
    float values[21];
};
static_assert(sizeof(FlyingHandlingRecord) == 0x58);

// handling.cfg '%' line: columns B-H, then O (camera height), then I-N.
struct BoatHandlingRecord {
    int32_t id;
    float values[7];
    float lookLRBehindCamHeight;
    float moveResistance[3];
    float turnResistance[3];
};
static_assert(sizeof(BoatHandlingRecord) == 0x3C);

}  // namespace game
