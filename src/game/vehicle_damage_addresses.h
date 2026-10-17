#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

namespace game {

// CAutomobile::m_damageManager; CDamageManager's native bonnet state calls.
constexpr size_t kDamageManager = 0x5A0;
constexpr int32_t kDamageBonnet = 0;
// CPhysical::m_pMovingList, populated by CWorld::Add for a moving entity.
constexpr size_t kDamageMovingList = 0xB4;
inline constexpr core::PatternSite kDamageWorldAdd = {
    "CWorld::Add", 0x563220, "56 8B 74 24 08 8B 46 18 85 C0 74 1D"};
inline constexpr core::PatternSite kDamageRestoreCamera = {
    "CCamera::Restore", 0x50B930, "53 33 DB 56 8B F1 57 53 6A FF C6 46"};
inline constexpr core::PatternSite kDamageSetDoor = {
    "CDamageManager::SetDoorStatus", 0x6C21C0, "8B 44 24 04 85 C0 7C 0D 83 F8 06"};
inline constexpr core::PatternSite kDamageGetDoor = {
    "CDamageManager::GetDoorStatus", 0x6C2230, "8B 44 24 04 85 C0 7C 0D 83 F8 06"};
inline constexpr core::PatternSite kDamageApplyDoor = {
    "CAutomobile::SetDoorDamage", 0x6B1600, "6A FF 68 78 81 84 00 64 A1 00 00 00"};
// RenderWare atomic render bit and CVisibilityPlugins component state bits.
constexpr uint8_t kDamageRender = 4;
constexpr uint16_t kDamageIntactAtomic = 1;
constexpr uint16_t kDamageBrokenAtomic = 2;

}  // namespace game
