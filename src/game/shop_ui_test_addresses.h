#pragma once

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

}  // namespace game
