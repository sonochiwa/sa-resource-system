#pragma once

#include "converter/formats/byte_reader.h"

#include <array>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

// 2D Effect geometry plugin: lights, particles, ped attractors and the other
// effects the game places at points of a model. Field names follow the game's
// use of each value.
namespace formats {

enum class EffectType : uint32_t {
    Light = 0,
    Particle = 1,
    PedAttractor = 3,
    SunGlare = 4,
    Interior = 5,
    EntryExit = 6,
    Roadsign = 7,
    TriggerPoint = 8,
    CoverPoint = 9,
    Escalator = 10,
};

struct LightEffect {
    Rgba colour;
    float coronaFarClip = 0.0f;
    float pointLightRange = 0.0f;
    float coronaSize = 0.0f;
    float shadowSize = 0.0f;
    uint8_t flashType = 0;
    uint8_t coronaReflection = 0;
    uint8_t flareType = 0;
    uint8_t shadowColourMultiplier = 0;
    // First flag byte in bits 0-7, second in bits 8-15.
    uint16_t flags = 0;
    std::string coronaTexture;
    std::string shadowTexture;
    uint8_t shadowZDistance = 0;
    // The 76-byte form has no direction; the game then uses (0, 0, 100).
    bool hasDirection = false;
    std::array<int8_t, 3> direction{0, 0, 100};
};

struct ParticleEffect {
    std::string name;
};

struct PedAttractorEffect {
    int32_t type = 0;
    Vec3 queueDirection;
    Vec3 useDirection;
    Vec3 forwardDirection;
    std::string script;
    int32_t probability = 0;
    int16_t lookAt = 0;
    int16_t flags = 0;
};

struct SunGlareEffect {};

struct InteriorEffect {
    uint8_t type = 0;
    int8_t group = 0;
    uint8_t width = 0;
    uint8_t depth = 0;
    uint8_t height = 0;
    int8_t door = 0;
    // Left, right and top wall: door start and end, then window start and end.
    std::array<int8_t, 6> doorLimits{};
    std::array<int8_t, 6> windowLimits{};
    std::array<int8_t, 3> noGoLeft{};
    std::array<int8_t, 3> noGoBottom{};
    std::array<int8_t, 3> noGoWidth{};
    std::array<int8_t, 3> noGoDepth{};
    uint8_t seed = 0;
    uint8_t status = 0;
    float rotation = 0.0f;
};

struct EntryExitEffect {
    float enterAngle = 0.0f;
    Vec2 radius;
    Vec3 exitPosition;
    float exitAngle = 0.0f;
    int16_t interior = 0;
    // First flag byte in bits 0-7, second in bits 8-15.
    uint16_t flags = 0;
    uint8_t skyColour = 0;
    std::string name;
    // The 40-byte form ends before the times and the second flag byte.
    bool hasTimes = false;
    uint8_t timeOn = 0;
    uint8_t timeOff = 0;
};

struct RoadsignEffect {
    Vec2 size;
    Vec3 rotation;
    uint16_t flags = 0;
    // Decoded from flags: 1-4 lines, 2/4/8/16 characters per line, palette 0-3.
    uint8_t lineCount = 0;
    uint8_t charsPerLine = 0;
    uint8_t palette = 0;
    std::array<std::string, 4> lines;
};

struct TriggerPointEffect {
    int32_t id = 0;
};

struct CoverPointEffect {
    Vec2 direction;
    uint8_t usage = 0;
};

struct EscalatorEffect {
    Vec3 bottom;
    Vec3 top;
    Vec3 end;
    uint8_t direction = 0;
};

using EffectData =
    std::variant<LightEffect, ParticleEffect, PedAttractorEffect, SunGlareEffect, InteriorEffect,
                 EntryExitEffect, RoadsignEffect, TriggerPointEffect, CoverPointEffect,
                 EscalatorEffect>;

struct Effect2d {
    Vec3 position;
    uint32_t type = 0;
    uint32_t payloadSize = 0;
    EffectData data;
};

// Fails on an unknown type or a payload size the type does not have.
ParseStatus ParseEffects2d(ByteSpan data, std::vector<Effect2d>& effects);

const char* EffectTypeName(uint32_t type);

}
