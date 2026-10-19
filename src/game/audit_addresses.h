#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// Debug file audit only: the game's own file openers (companion of
// game/addresses.h).
namespace game {

constexpr uintptr_t kAuditGameCodeStart = 0x401000;
constexpr uintptr_t kAuditGameCodeEnd = 0x1577000;
// CTimer::ms_fTimeStep, 1 at the original 50 Hz physics rate.
constexpr uintptr_t kAuditTimeStep = 0xB7CB5C;
// CVehicle::m_fHealth and the native packed CEntity status.
constexpr size_t kAuditCarHealth = 0x4C0;
constexpr uint8_t kAuditStatusShift = 3;
constexpr uint8_t kAuditWreckedStatus = 5;
inline constexpr core::PatternSite kAuditFixCar = {
    "CAutomobile::Fix", 0x6A3440, "6A FF 64 A1 00 00 00 00 68 08 7F 84 00"};

inline constexpr core::PatternSite kAuditFindPlayerWanted = {
    "FindPlayerWanted", 0x56E230, "8B 44 24 04 85 C0 7D 07"};
inline constexpr core::PatternSite kAuditSetMaximumWanted = {
    "CWanted::SetMaximumWantedLevel", 0x561E70, "8B 44 24 04 83 F8 06"};
inline constexpr core::PatternSite kAuditSetWanted = {
    "CWanted::SetWantedLevel", 0x562470, "A0 71 91 96 00 84 C0"};
// CPed::m_ePedState and m_fHealth; CWanted::m_nWantedLevel.
constexpr size_t kAuditPedState = 0x530;
constexpr size_t kAuditPedHealth = 0x540;
constexpr size_t kAuditWantedLevel = 0x2C;
constexpr int32_t kAuditPedDie = 54;
constexpr int32_t kAuditPedDieByStealth = 56;
constexpr int32_t kAuditPedArrested = 63;

inline constexpr core::PatternSite kLoadSceneCollision = {
    "CStreaming::LoadSceneCollision", 0x40ED80, "56 8B 74 24 08 6A 01 83 EC 0C"};
inline constexpr core::PatternSite kFindGround3D = {
    "CWorld::FindGroundZFor3DCoord", 0x5696C0, "83 EC 38 8B 44 24 3C 8B 4C 24 40"};

// fopen(const char* path, const char* mode) of the statically linked C
// runtime; CFileMgr::OpenFile jumps here and RenderWare's file streams call
// it: push 40h (_SH_DENYNO); push mode; push path; call _fsopen.
inline constexpr core::PatternSite kCrtFopen = {"fopen", 0x8232D8,
                                                "6A 40 FF 74 24 0C FF 74 24 0C|E9 ?? ?? ?? ??"};

// CGame::currArea: the interior the world shows (0 outside).
constexpr uintptr_t kCurrentArea = 0xB72914;
// CEntity::m_nAreaCode: the interior an entity is in.
constexpr size_t kEntityAreaCode = 0x2F;

}  // namespace game
