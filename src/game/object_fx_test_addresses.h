#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

namespace game {

inline constexpr core::PatternSite kObjectCreateEntityFx = {
    "Fx_c::CreateEntityFx", 0x4A11E0, "64 A1 00 00 00 00 8B 54 24 08 6A FF"};
inline constexpr core::PatternSite kObjectUvExists = {
    "RpMaterialUVAnimExists", 0x7CC530, "8B 4C 24 04 8B 15 D0 B8 C9 00 33 C0"};
// Fx_c has seventeen system pointers before its entity list head.
constexpr uintptr_t kObjectFxListHead = 0xA9AE44;
constexpr size_t kObjectFxNext = 4;
constexpr size_t kObjectFxSystem = 8;
constexpr size_t kObjectFxEntity = 12;
constexpr size_t kObjectFxPlayStatus = 0x50;
constexpr size_t kObjectFxCurrentTime = 0x54;
constexpr uintptr_t kObjectUvMaterialOffset = 0xC9B8D0;
constexpr uint8_t kObjectAtomicType = 1;

}  // namespace game
