#pragma once

#include "core/pattern_hook.h"

#include <cstdint>

namespace game {

// CWorld::FindObjectsOfTypeInRange: sub esp,18h; push ebx/ebp/esi/edi.
inline constexpr core::PatternSite kRoleFindEntities = {
    "CWorld::FindObjectsOfTypeInRange", 0x564C70, "83 EC 18 53 55 56 57"};
// CRenderer::RenderOneNonRoad(CEntity*): push esi; mov esi,[esp+8].
inline constexpr core::PatternSite kRoleRenderEntity = {
    "CRenderer::RenderOneNonRoad", 0x553260, "56 8B 74 24 08 8A 46 36"};
// CTimeModelInfo::GetTimeInfo(): lea eax,[ecx+20h]; ret.
inline constexpr core::PatternSite kRoleTimeInfo = {
    "CTimeModelInfo::GetTimeInfo", 0x4C5670, "8D 41 20 C3"};
// CClock::ms_nGameClockHours and ms_nGameClockMinutes.
constexpr uintptr_t kRoleClockHours = 0xB70153;
constexpr uintptr_t kRoleClockMinutes = 0xB70152;

}  // namespace game
