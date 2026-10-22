#pragma once

#include "core/pattern_hook.h"

#include <cstddef>

namespace game {

// Optional Debug weapon-role checks; native entries verified before use.
inline constexpr core::PatternSite kRoleGiveWeapon = {
    "CPed::GiveWeapon", 0x5E6080, "51 53 8B 5C 24 0C 55 56 57"};
inline constexpr core::PatternSite kRoleSelectWeapon = {
    "CPed::SetCurrentWeapon(type)", 0x5E6280, "8B 44 24 04 56 6A 01 50"};
inline constexpr core::PatternSite kRoleGunFlash = {
    "CPed::DoGunFlash", 0x5DF340, "56 8B F1 8B 86 F4 04 00 00"};
inline constexpr core::PatternSite kRoleGunFlashAlpha = {
    "CPed::SetGunFlashAlpha", 0x5DF400, "53 8A 5C 24 08 84 DB 55 56"};
inline constexpr core::PatternSite kRoleFindFrame = {
    "CClumpModelInfo::GetFrameFromName", 0x4C5400, "83 EC 08 8B 44 24 10 8B 54 24 0C"};
inline constexpr core::PatternSite kRoleJetpackCheat = {
    "CCheat::JetpackCheat", 0x439600, "64 A1 00 00 00 00 6A FF 68 43 75 83 00"};
inline constexpr core::PatternSite kRoleJetpackTask = {
    "CPedIntelligence::GetTaskJetPack", 0x601110, "56 8B F1 8B 0E E8 D6 E7 FD FF"};
// CPed::m_pIntelligence and m_pWeaponObject (also used by DoGunFlash).
constexpr size_t kRolePedIntelligence = 0x47C;
constexpr size_t kRoleWeaponClump = 0x4F4;
// CTaskSimpleJetPack (0x70 bytes): clump, two FX pointers and FX key time.
constexpr size_t kRoleJetpackClump = 0x40;
constexpr size_t kRoleJetpackFx = 0x64;
constexpr size_t kRoleJetpackFxTime = 0x6C;
// CControllerState::ButtonCross, used by GetAccelerate for jetpack thrust.
constexpr size_t kRolePadThrust = 0x20;

}  // namespace game
