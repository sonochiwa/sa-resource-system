#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// Debug content test only: what the new-vehicle behaviour checks read and
// call (companion of game/test_addresses.h). Each function is verified
// before the test starts.
namespace game {

// CEntity::Teleport(CVector, bool resetRotation), __thiscall, in the vtable
// of every entity class the test moves (CAutomobile, CPlane, CBoat,
// CPlayerPed).
constexpr size_t kEntityTeleportSlot = 14;
// CPlaceable::m_matrix (CMatrix*), whose forward vector is at 0x10 and
// position at 0x30.
constexpr size_t kPlaceableMatrix = 0x14;
constexpr size_t kMatrixForward = 0x10;
constexpr size_t kMatrixPosition = 0x30;
// CPhysical::m_vecMoveSpeed and m_fMass.
constexpr size_t kPhysicalMoveSpeed = 0x44;
constexpr size_t kPhysicalMass = 0x8C;
// CVehicle::vehicleFlags.bSirenOrAlarm: bit 7 of the byte at 0x42D.
constexpr size_t kVehicleSirenByte = 0x42D;
constexpr uint8_t kVehicleSirenBit = 0x80;
// CVehicle::m_pDriver.
constexpr size_t kVehicleDriver = 0x460;
// CVehicle::vehicleFlags.bEngineOn: bit 4 of the byte at 0x428; m_GasPedal.
constexpr size_t kVehicleEngineByte = 0x428;
constexpr uint8_t kVehicleEngineBit = 0x10;
constexpr size_t kVehicleGasPedal = 0x49C;
// CPlane::m_fSteeringUpDown (pitch input), m_fAccelerationBreakStatus
// (throttle input, -1 to 1) and m_fPropSpeed, set by
// CPlane::ProcessControlInputs from the pad.
constexpr size_t kPlanePitchInput = 0x98C;
constexpr size_t kPlaneThrottle = 0x994;
constexpr size_t kPlanePropSpeed = 0x9C4;
// CEntity::m_nStatus: bits 3-7 of the byte at 0x36 (0 is STATUS_PLAYER).
constexpr size_t kEntityStatusByte = 0x36;
constexpr uint8_t kEntityStatusKeep = 0x07;

// CCoronas::RegisterCorona(uint32 id, CEntity* attachTo, uint8 r, g, b, a,
// const CVector* pos, float size, float farClip, uint8 type, flare, refl,
// losCheck, trail, float normalAngle, bool neonFade, float pullTowardsCam,
// bool fullBright, float fadeSpeed, bool onlyFromBelow, bool whiteCore),
// the overload with a corona type: movzx edx,byte [esp+28h]. Open Limit
// Adjuster rewrites the table address of the next instruction.
inline constexpr core::PatternSite kRegisterCorona = {"CCoronas::RegisterCorona", 0x6FC580,
                                                      "0F B6 54 24 28|E9 ?? ?? ?? ??"};
// CAutomobile::PreRender registers the siren lights of the models its switch
// at 0x6AB350 names (the police cars, ENFORCER, AMBULAN, FIRETRUK, FBIRANCH)
// attached to the vehicle with the ID vehicle + 0x15 + light (calls at
// 0x6ABA60 for the four two-colour lights, 0x6ABC69 for the single-colour
// one; the taxi light uses + 0x11). The light positions are chosen by a
// second switch on the model (0x6ACD94), not read from the model.
constexpr uint32_t kSirenCoronaIdBase = 0x15;
constexpr uint32_t kSirenLightCount = 4;
// CEntity::PreRender(), __thiscall: the slot that holds CAutomobile::PreRender
// (0x6AAB50) in the CAutomobile vtable (0x871164 of 0x871120).
constexpr size_t kEntityPreRenderSlot = 17;
// CCamera::GetScreenFadeStatus(), __thiscall on TheCamera: fld [ecx+0BFCh]
// (m_fFadeAlpha); 2 while the screen is faded out. Idle (0x53E920) then
// skips CRenderer::ConstructRenderList and CRenderer::PreRender (cmp eax,2;
// je at 0x53E9C3), so no vehicle registers its lights.
inline constexpr core::PatternSite kGetScreenFadeStatus = {"CCamera::GetScreenFadeStatus",
                                                           0x50AE20, "D9 81 FC 0B 00 00"};
constexpr int32_t kScreenFadedOut = 2;
// CVehicle::m_nCreatedBy; 2 (MISSION_VEHICLE) keeps the game from removing
// the vehicle.
constexpr size_t kVehicleCreatedBy = 0x4A4;
constexpr uint8_t kMissionVehicle = 2;

// CTimer::m_snTimeInMilliseconds (game time).
constexpr uintptr_t kGameTime = 0xB7CB84;

// CCarEnterExit::SetPedInCarDirect(CPed*, CVehicle*, int32 seat, bool
// driver), relocated: nop, then a jump.
inline constexpr core::PatternSite kSetPedInCarDirect = {"CCarEnterExit::SetPedInCarDirect",
                                                         0x650280, "90 E9 ?? ?? ?? ??"};
// CWaterLevel::GetWaterLevelNoWaves(CVector, float* level, float*, float*).
inline constexpr core::PatternSite kGetWaterLevelNoWaves = {
    "CWaterLevel::GetWaterLevelNoWaves", 0x6E8580, "51 D9 44 24 08 53 D8 0D"};
// CStreaming::LoadScene(const CVector*).
inline constexpr core::PatternSite kLoadScene = {"CStreaming::LoadScene", 0x40EB70,
                                                 "83 EC 1C 55 8B 6C 24 24"};
// CPlaceable::SetHeading(float), __thiscall; preserves the position.
inline constexpr core::PatternSite kSetHeading = {
    "CPlaceable::SetHeading", 0x43E0C0, "8B C1 8B 48 14 85 C9 74 05"};

}  // namespace game
