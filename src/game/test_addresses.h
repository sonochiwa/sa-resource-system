#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// Debug content test only: the game functions and data it drives (companion
// of game/addresses.h). Each function is verified before the test starts.
namespace game {

// CCheat::VehicleCheat(int32 model): the vehicle cheats' spawner; returns
// the CVehicle placed in front of the player (nop; jmp to the body).
inline constexpr core::PatternSite kVehicleCheat = {"CCheat::VehicleCheat", 0x43A0B0,
                                                    "90 E9 ?? ?? ?? ??|E9 ?? ?? ?? ??"};
// CTheCarGenerators::CreateCarGenerator(CVector, float angle, int32 model,
// int16 colours x2, uint8 force spawn, alarm, lock, uint16 delays x2, uint8
// IPL, bool ignore population limit): mov ecx,[esp+14h] (the model).
inline constexpr core::PatternSite kCreateCarGenerator = {
    "CTheCarGenerators::CreateCarGenerator", 0x6F31A0, "8B 4C 24 14 83 F9 FF"};
// CStreaming::RequestSpecialModel(int32 id, const char* name, int32 flags):
// binds the IMG entry of that name to a special character slot and requests
// it (sub esp,8; push ebx; mov ebx,[esp+10h]; push ebp).
inline constexpr core::PatternSite kRequestNamedModel = {
    "CStreaming::RequestSpecialModel", 0x409D10, "83 EC 08 53 8B 5C 24 10 55"};
// CStreaming::DeleteAllRwObjects(): deletes the RW objects of the buildings,
// objects and dummies of every sector that are not being rendered or kept
// by the streaming (mov eax,[TheCamera.m_matrix]; sub esp,14h; test eax,eax).
inline constexpr core::PatternSite kDeleteAllRwObjects = {
    "CStreaming::DeleteAllRwObjects", 0x4090A0, "A1 ?? ?? ?? ?? 83 EC 14 85 C0"};
// Marker templates retain model references outside the world's RW objects.
inline constexpr core::PatternSite kShutdown3dMarkers = {
    "C3dMarkers::Shutdown", 0x722710, "53 56 57 BE B8 DD C7 00 33 DB"};
inline constexpr core::PatternSite kInit3dMarkers = {
    "C3dMarkers::Init", 0x724E40, "83 EC 10 53 55 56 C7 44 24 14 00 00 00 00"};
constexpr int32_t kHoopModel = 1316;
constexpr int32_t kCylinderModel = 1317;
constexpr int32_t kDiamondMarkerModel = 1559;
// MODEL_MALE01: CStreaming::Init requests it for good (the game "crashes
// without it"), and CStreaming::RequestModelStream (0x40CBA0) streams no
// animation block while it is not loaded.
constexpr int32_t kMaleModel = 7;
// FindPlayerCoors(CVector* out, int32 player).
inline constexpr core::PatternSite kFindPlayerCoors = {"FindPlayerCoors", 0x56E010,
                                                       "8B 44 24 08 33 D2 3B C2"};
// CGenericGameStorage::CheckSlotDataValid(int32 slot): sub esp,104h.
inline constexpr core::PatternSite kCheckSlotDataValid = {
    "CGenericGameStorage::CheckSlotDataValid", 0x5D1380, "81 EC 04 01 00 00 56"};
// C_PcSave::SaveSlot(int32 slot), __thiscall on s_PcSaveHelper.
inline constexpr core::PatternSite kSaveSlot = {"C_PcSave::SaveSlot", 0x619060,
                                                "0F BE 44 24 04 50 E8"};
constexpr uintptr_t kPcSaveHelper = 0xC17034;
// CMenuManager::DoSettingsBeforeStartingAGame(), __thiscall on the menu.
inline constexpr core::PatternSite kDoSettingsBeforeStartingAGame = {
    "CMenuManager::DoSettingsBeforeStartingAGame", 0x573330, "56 8B F1 57 33 C0"};
// FrontEndMenuManager and its m_bDontDrawFrontEnd and m_bLoadingData.
constexpr uintptr_t kFrontEndMenuManager = 0xBA6748;
constexpr uintptr_t kMenuDontDrawFrontEnd = 0xBA677A;
constexpr uintptr_t kMenuLoadingData = 0xBA67A8;
// CMenuManager::SwitchToNewScreen(int8 screen): push esi; mov esi,ecx;
// mov al,[esi+15Dh] (the current screen).
inline constexpr core::PatternSite kSwitchMenuScreen = {
    "CMenuManager::SwitchToNewScreen", 0x573680, "56 8B F1 8A 86 5D 01 00 00"};
// CMenuManager::m_nCurrentScreen and m_SelectedSlot; SCREEN_LOAD_FIRST_SAVE
// lets ProcessFileActions validate and load the slot in the frontend phase.
constexpr uintptr_t kMenuCurrentScreen = 0xBA68A5;
constexpr uintptr_t kMenuSelectedSave = 0xBA68A7;
constexpr int8_t kMenuLoadFirstSave = 13;
constexpr int8_t kMenuNewGameAsk = 6;
constexpr int8_t kMenuLoadError = 20;

// CTheCarGenerators::CarGeneratorArray[500] of 0x20 bytes: int16 model at 0,
// uint16 generate count (0xFFFF = always) at 0x1A, bool used at 0x1D.
constexpr uintptr_t kCarGenerators = 0xC27AD0;
constexpr size_t kCarGeneratorCount = 500;
constexpr size_t kCarGeneratorSize = 0x20;
constexpr size_t kCarGeneratorGenerateCount = 0x1A;
constexpr size_t kCarGeneratorUsed = 0x1D;

// CPools::ms_pVehiclePool: objects, byte map (bit 7 = free), size; the
// elements are 0xA18 bytes. CEntity::m_nModelIndex is the int16 at 0x22.
constexpr uintptr_t kVehiclePool = 0xB74494;
constexpr size_t kVehiclePoolElementSize = 0xA18;
constexpr size_t kEntityModelIndex = 0x22;

// FindPlayerPed(int32 player) and RpAnimBlendClumpGetFirstAssociation
// (RpClump*): the player's CPed and the first animation playing on a clump
// (mov eax,[esp+4]; nop; then a jump into the relocated body).
inline constexpr core::PatternSite kFindPlayerPed = {"FindPlayerPed", 0x56E210,
                                                     "8B 44 24 04 85 C0 7D 07"};
inline constexpr core::PatternSite kClumpFirstAssociation = {
    "RpAnimBlendClumpGetFirstAssociation", 0x4D15E0, "8B 44 24 04 90 E9|E9 ?? ?? ?? ??"};
// CEntity::m_pRwObject; CAnimBlendAssociation: the link to the next one at
// 4 (the link points at the next association's link), float blend amount at
// 0x18 and int16 animation ID at 0x2C.
constexpr size_t kEntityRwObject = 0x18;
constexpr size_t kAssociationLink = 0x04;
constexpr size_t kAssociationBlendAmount = 0x18;
constexpr size_t kAssociationAnimationId = 0x2C;

// CPad::Pads[0]: CControllerState NewState at 0, the state the game reads
// after CPad::UpdatePads: int16 LeftStickX at 0 and LeftStickY at 2 (-128
// is forward), ButtonSquare (jump on foot) at 0x1C, ButtonCross (sprint)
// at 0x20.
constexpr uintptr_t kPlayerPad = 0xB73458;
constexpr size_t kPadLeftStickX = 0x00;
constexpr size_t kPadLeftStickY = 0x02;
constexpr size_t kPadButtonSquare = 0x1C;
constexpr size_t kPadButtonCross = 0x20;
// CPad::DisablePlayerControls: uint16 after Phase, Mode and ShakeDur.
constexpr size_t kPadDisablePlayerControls = 0x10E;
// CTimer pauses: gameplay helpers must not advance while the game is paused.
constexpr uintptr_t kCodePause = 0xB7CB48;
constexpr uintptr_t kUserPause = 0xB7CB49;
// CTheScripts::IsPlayerOnAMission(): reads the mission flag in ScriptSpace.
inline constexpr core::PatternSite kPlayerOnMission = {
    "CTheScripts::IsPlayerOnAMission", 0x464D50, "A1 AC 76 A4 00|E9 ?? ?? ?? ??"};

// Performance autotest (perf_test.h). CTheScripts::Process(): mov al,[...];
// hooked to keep the mission scripts from moving the player or the camera.
inline constexpr core::PatternSite kScriptsProcess = {"CTheScripts::Process", 0x46A000,
                                                      "A0 ?? ?? ?? ?? 83 EC 10|E9 ?? ?? ?? ??"};
// CCamera::Fade(float duration, uint16 direction) and
// CCamera::SetCameraDirectlyBehindForFollowPed_CamOnAString(), __thiscall on
// TheCamera (render_test_addresses.h, with AddPed, the clock and weather).
inline constexpr core::PatternSite kCameraFade = {"CCamera::Fade", 0x50AC20, "E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kCameraBehindPlayer = {
    "CCamera::SetCameraDirectlyBehindForFollowPed_CamOnAString", 0x50BD40,
    "56 8B F1 6A FF C6 46 1A 01|E9 ?? ?? ?? ??"};
// Direction 1 removes the black overlay; direction 0 fades to black.
constexpr uint16_t kFadeToGame = 1;
// CWorld::FindGroundZForCoord(float x, float y): sub esp,38h.
inline constexpr core::PatternSite kFindGroundZ = {"CWorld::FindGroundZForCoord", 0x569660,
                                                   "83 EC 38 8B 44 24 3C|E9 ?? ?? ?? ??"};
// CColModel::m_nColSlot (uint8): the COL slot whose archive gave the model its
// collision.
constexpr size_t kColModelSlot = 0x28;
// CPopulation::PedDensityMultiplier and CCarCtrl::CarDensityMultiplier.
constexpr uintptr_t kPedDensityMultiplier = 0x8D2530;
constexpr uintptr_t kCarDensityMultiplier = 0x8A5B20;
// CPed::m_fCurrentRotation and m_fAimingRotation.
constexpr size_t kPedCurrentRotation = 0x558;
constexpr size_t kPedAimingRotation = 0x55C;

}  // namespace game
