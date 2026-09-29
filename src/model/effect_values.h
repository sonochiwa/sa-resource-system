#pragma once

#include "core/json.h"

#include <cstddef>
#include <cstdint>
#include <vector>

struct cgltf_node;

// The names gtasa-extras.schema.json gives the values and flag bits of the
// 2dfx effects, shared by the converter, which writes them, and the loaders,
// which turn them back into the 2dfx plugin stream. A value without a name
// is stored as its integer.
namespace model {

struct EffectBit {
    uint16_t bit;
    const char* name;
};

extern const char* const kFlashNames[14];
extern const char* const kFlareNames[3];
extern const EffectBit kLightFlagBits[11];
extern const char* const kAttractorNames[10];
extern const char* const kInteriorNames[9];
extern const char* const kCoverUsageNames[3];
extern const char* const kEscalatorDirectionNames[2];
extern const char* const kPaletteNames[4];
extern const EffectBit kEntryExitFlagBits[16];

// Light flag bits 1-2 hold the fog type.
constexpr uint16_t kFogTypeMask = 0x0006;
constexpr int kFogTypeShift = 1;
// The light flag bits no name covers.
constexpr uint16_t kUnnamedLightFlags = 0xE000;
// Road sign flag bits 0-5 hold the line count, characters per line and palette.
constexpr uint16_t kRoadsignLayoutBits = 0x003F;
// Interior type of the test room, which has a name but no table index.
constexpr int kInteriorTest = 99;

// An enum key holding a name of the table or the stored integer: the value,
// or fallback when the key is absent or names no entry.
int EnumValue(const core::JsonValue* value, const char* const* names, size_t count, int fallback);

// The bits of the flag names an array lists.
uint16_t NamedBits(const core::JsonValue* names, const EffectBit* bits, size_t count);

// The payload of a light 2dfx (t2dEffectLightStreamData) for a corona node:
// the 80-byte form with the corona's direction, else the 76-byte form, for
// which the 2dfx reader (0x6F9FD0) takes the direction (0, 0, 100).
std::vector<uint8_t> LightPayload(const cgltf_node& node, const core::JsonValue& corona);

}  // namespace model
