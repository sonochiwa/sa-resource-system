#pragma once

#include "core/pattern_hook.h"

#include <cstddef>

// Debug pose test only, GTA San Andreas 1.0 US. The script is an isolated
// CRunningScript; ProcessOneCommand executes one bounded integer command.
namespace game {

inline constexpr core::PatternSite kPoseScriptInit = {
    "CRunningScript::Init", 0x4648E0, "E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kPoseScriptStep = {
    "CRunningScript::ProcessOneCommand", 0x469EB0, "66 FF 05 F4 47 A4 00"};
inline constexpr core::PatternSite kPosePedRef = {
    "CPools::GetPedRef", 0x54FF60, "8B 4C 24 04 56 8B 35 90 44 B7 00"};
inline constexpr core::PatternSite kPoseVehicleRef = {
    "CPools::GetVehicleRef", 0x54FFC0, "8B 4C 24 04 56 8B 35 94 44 B7 00"};
constexpr size_t kPoseScriptSize = 0xE0;
constexpr size_t kPoseScriptBaseIp = 0x10;
constexpr size_t kPoseScriptIp = 0x14;
// CPed::bInVehicle; CWeapon slot two (pistol), sizeof and total ammo.
constexpr size_t kPosePedInVehicleByte = 0x46D;
constexpr size_t kPosePedWeapons = 0x5A0;
constexpr size_t kPoseWeaponSize = 0x1C;
constexpr size_t kPoseWeaponAmmo = 0x0C;
// CControllerState::RightShoulder1 (aim), ButtonCircle (fire).
constexpr size_t kPosePadAim = 0x0C;
constexpr size_t kPosePadFire = 0x22;

}  // namespace game
