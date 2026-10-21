#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

namespace game {

// CWorld::Players[0], CPlayerInfo::m_pPed and m_nMoney (SDK size 0x190).
constexpr uintptr_t kShopTestPlayerInfo = 0xB7CD98;
constexpr size_t kShopTestPlayerMoney = 0xB8;
// CGarages::aGarages, NumGarages and the native CGarage layout.
constexpr uintptr_t kShopTestGarages = 0x96C048;
constexpr uintptr_t kShopTestGarageCount = 0x96C024;
constexpr size_t kShopTestGarageSize = 0xD8;
constexpr size_t kShopTestGarageName = 0x44;
constexpr size_t kShopTestGarageType = 0x4C;
constexpr size_t kShopTestGarageDoor = 0x4D;
constexpr size_t kShopTestGarageFlags = 0x4E;
constexpr size_t kShopTestGarageOriginalType = 0x4F;
constexpr int32_t kShopTestMaximumGarages = 50;
constexpr uint8_t kShopTestTransfender = 38;
constexpr size_t kShopTestGarageAxisA = 0x0C;
constexpr size_t kShopTestGarageAxisB = 0x14;
constexpr size_t kShopTestGarageWidth = 0x20;
constexpr size_t kShopTestGarageDepth = 0x24;
// Hoodlum's CGarages::ActivateGarage relocation and body: int16 index,
// array stride, then clear only the inactive bit. Refuse a different target.
inline constexpr core::PatternSite kShopTestActivateGarage = {
    "CGarages::ActivateGarage", 0x447CD0, "E9 1B FB 11 01"};
inline constexpr core::PatternSite kShopTestActivateGarageBody = {
    "CGarages::ActivateGarage body", 0x15677F0,
    "0F BF 44 24 04 69 C0 D8 00 00 00 05 48 C0 96 00 80 60 4E FD"};
inline constexpr core::PatternSite kShopTestContainsPoint = {
    "CGarage::IsPointInsideGarage", 0x448740, "51 D9 44 24 10 D8 59 08"};

}  // namespace game
