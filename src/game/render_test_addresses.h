#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// Debug render test only: the game functions and data it drives (companion
// of game/addresses.h). Each site is verified before the test starts.
namespace game {

// RsCameraShowRaster(RwCamera*): presents the frame (a Hoodlum jump).
inline constexpr core::PatternSite kShowRaster = {"RsCameraShowRaster", 0x619440,
                                                  "E9 ?? ?? ?? ??"};
// CRenderer::RenderEverythingBarRoads(): push ecx; mov eax,[RwEngineInstance]
inline constexpr core::PatternSite kRenderEverythingBarRoads = {
    "CRenderer::RenderEverythingBarRoads", 0x553AA0, "51 A1 24 7B C9 00"};
// CClock::SetGameClock(uint8 hours, uint8 minutes, uint8 day).
inline constexpr core::PatternSite kSetGameClock = {"CClock::SetGameClock", 0x52D150,
                                                    "A1 84 CB B7 00 8A 4C 24 04"};
// CWeather::ForceWeatherNow(int16 type) (a Hoodlum jump).
inline constexpr core::PatternSite kForceWeatherNow = {"CWeather::ForceWeatherNow", 0x72A4F0,
                                                       "E9 ?? ?? ?? ??"};
// CCamera::SetCamPositionForFixedMode(const CVector& source, const CVector&
// up), __thiscall on TheCamera.
inline constexpr core::PatternSite kSetCamPositionForFixedMode = {
    "CCamera::SetCamPositionForFixedMode", 0x50BEC0, "8B 54 24 04 56 8B 32"};
// CCamera::TakeControlNoEntity(const CVector& target, int16 switchType,
// int32 who), __thiscall on TheCamera.
inline constexpr core::PatternSite kTakeControlNoEntity = {"CCamera::TakeControlNoEntity",
                                                           0x50C8B0, "8B 44 24 0C 83 F8 02"};
// CCustomBuildingRenderer::AtomicSetup(RpAtomic*): picks the building or the
// day/night pipeline.
inline constexpr core::PatternSite kBuildingAtomicSetupAll = {
    "CCustomBuildingRenderer::AtomicSetup", 0x5D7F00, "56 57 8B 7C 24 0C 8B 77 18"};
// CCustomBuildingDNPipeline::PreRenderUpdate(RpClump*, bool): blends the
// day and night vertex colours into the prelight.
inline constexpr core::PatternSite kNightPreRenderUpdate = {
    "CCustomBuildingDNPipeline::PreRenderUpdate", 0x5D72C0, "8B 4C 24 04 8D 44 24 08 50"};
// RpClumpForAllAtomics(RpClump*, RpAtomicCallBack, void*).
inline constexpr core::PatternSite kRpClumpForAllAtomics = {"RpClumpForAllAtomics", 0x749B70,
                                                           "8B 44 24 04 53 55 56 57 8D 78 08"};
// RpClumpRender(RpClump*).
inline constexpr core::PatternSite kRpClumpRender = {"RpClumpRender", 0x749B20,
                                                     "8B 44 24 04 53 55 56 8B 70 08"};
// RwTexDictionaryStreamRead(RwStream*), after the dictionary chunk header.
inline constexpr core::PatternSite kTexDictionaryStreamRead = {"RwTexDictionaryStreamRead",
                                                               0x804C30, "83 EC 18 8D 44 24 08"};
// RwTexDictionarySetCurrent(RwTexDictionary*) and RwTexDictionaryGetCurrent().
inline constexpr core::PatternSite kTexDictionarySetCurrent = {"RwTexDictionarySetCurrent",
                                                               0x7F3A70, "8B 0D 24 7B C9 00"};
inline constexpr core::PatternSite kTexDictionaryGetCurrent = {"RwTexDictionaryGetCurrent",
                                                               0x7F3A90, "A1 24 7B C9 00"};

// CPopulation::AddPed(ePedType, int32 model, const CVector&, bool wander) (a
// Hoodlum jump behind a nop).
inline constexpr core::PatternSite kAddPed = {"CPopulation::AddPed", 0x612710,
                                              "90 E9 ?? ?? ?? ??|E9 ?? ?? ?? ??"};

// CCutsceneMgr::SkipCutscene(): mov byte [CHud::m_BigMessage...],0
inline constexpr core::PatternSite kSkipCutscene = {"CCutsceneMgr::SkipCutscene", 0x5B1700,
                                                   "C6 05 40 AD BA 00 00"};

// CPed::Teleport(CVector, bool), __thiscall (FindPlayerPed is in test_addresses.h).
inline constexpr core::PatternSite kPedTeleport = {"CPed::Teleport", 0x5E4110,
                                                   "56 8B F1 8B 86 98 05 00 00"};
// CAutomobile::Teleport(CVector, bool resetRotation), __thiscall.
inline constexpr core::PatternSite kAutomobileTeleport = {"CAutomobile::Teleport", 0x6A9CA0,
                                                          "56 8B F1 56 E8"};

// TheCamera and CTheScripts::bDisplayHud.
constexpr uintptr_t kTheCamera = 0xB6F028;
constexpr uintptr_t kDisplayHud = 0xA444A0;
// CCutsceneMgr::ms_running.
constexpr uintptr_t kCutsceneRunning = 0xB5F851;
// FrontEndMenuManager.m_bHudOn, m_nRadarMode (2 is off) and m_bPrefsFrameLimiter.
constexpr uintptr_t kMenuHudOn = 0xBA6769;
constexpr uintptr_t kMenuRadarMode = 0xBA676C;
constexpr int32_t kRadarOff = 2;
constexpr uintptr_t kMenuFrameLimiter = 0xBA6794;
// eSwitchType JUMP_CUT and the camera's "script" owner.
constexpr int16_t kSwitchJumpCut = 2;
constexpr int32_t kCameraOwnerScript = 1;
// CPlaceable::m_matrix (CMatrixLink*); CMatrix holds right, forward, up and
// position as padded vectors of 16 bytes.
constexpr size_t kPlaceableMatrix = 0x14;
constexpr size_t kMatrixRight = 0x00;
constexpr size_t kMatrixForward = 0x10;
constexpr size_t kMatrixPosition = 0x30;
// ePedType PED_TYPE_CIVMALE.
constexpr int32_t kPedTypeCivilianMale = 4;
// eWeatherType WEATHER_EXTRASUNNY_LA.
constexpr int16_t kWeatherExtraSunny = 0;
// rwID_TEXDICTIONARY.
constexpr uint32_t kChunkTexDictionary = 0x16;

}  // namespace game
