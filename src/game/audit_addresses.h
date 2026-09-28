#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// Debug file audit only: the game's own file openers (companion of
// game/addresses.h).
namespace game {

// fopen(const char* path, const char* mode) of the statically linked C
// runtime; CFileMgr::OpenFile jumps here and RenderWare's file streams call
// it: push 40h (_SH_DENYNO); push mode; push path; call _fsopen.
inline constexpr core::PatternSite kCrtFopen = {"fopen", 0x8232D8,
                                                "6A 40 FF 74 24 0C FF 74 24 0C|E9 ?? ?? ?? ??"};
// CdStreamOpen(const char* path): a jump into the relocated Hoodlum body.
inline constexpr core::PatternSite kCdStreamOpen = {"CdStreamOpen", 0x4067B0, "E9 ?? ?? ?? ??"};

// CTheScripts::Process(): mov al,[...]; hooked to keep the mission scripts
// from moving the player or the camera during the tour.
inline constexpr core::PatternSite kScriptsProcess = {"CTheScripts::Process", 0x46A000,
                                                      "A0 ?? ?? ?? ?? 83 EC 10|E9 ?? ?? ?? ??"};
// CWorld::FindGroundZForCoord(float x, float y): sub esp,38h.
inline constexpr core::PatternSite kFindGroundZ = {"CWorld::FindGroundZForCoord", 0x569660,
                                                   "83 EC 38 8B 44 24 3C|E9 ?? ?? ?? ??"};
// CCamera::Fade(float duration, uint16 direction) and
// CCamera::SetCameraDirectlyBehindForFollowPed_CamOnAString(), __thiscall on
// TheCamera (render_test_addresses.h); direction 0 fades in.
inline constexpr core::PatternSite kCameraFade = {"CCamera::Fade", 0x50AC20, "E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kCameraBehindPlayer = {
    "CCamera::SetCameraDirectlyBehindForFollowPed_CamOnAString", 0x50BD40,
    "56 8B F1 6A FF C6 46 1A 01|E9 ?? ?? ?? ??"};
constexpr uint16_t kFadeIn = 0;
// CGame::currArea: the interior the world shows (0 outside).
constexpr uintptr_t kCurrentArea = 0xB72914;
// CEntity::m_nAreaCode: the interior an entity is in.
constexpr size_t kEntityAreaCode = 0x2F;

}  // namespace game
