#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

namespace game {

// CMenuSystem's two Menu pointers, active flags and current index.
constexpr uintptr_t kShopMenuPointers = 0xBA82D8;
constexpr uintptr_t kShopMenuActive = 0xBA82E0;
constexpr uintptr_t kShopMenuCurrent = 0xBA82E2;
// CMenuSystem::Menu, size0x418: type, column0 row GXT keys, row count
// and selected row. CheckForSelected reads the last field at0x415.
constexpr size_t kShopMenuType = 0x40;
constexpr size_t kShopMenuRowTitles = 0x41;
constexpr size_t kShopMenuRowCount = 0x3F6;
constexpr size_t kShopMenuSelected = 0x415;
constexpr size_t kShopMenuKeySize = 10;
constexpr size_t kShopMenuMaximumRows = 12;
inline constexpr core::PatternSite kShopMenuLayout = {
    "CMenuSystem::CheckForSelected", 0x5807E0,
    "0F B6 44 24 04 8A 88 E0 82 BA 00 84 C9 74 0E 8B 04 85 D8 82 BA 00 "
    "8A 80 15 04 00 00 C3"};
inline constexpr core::PatternSite kShopMenuRowsLayout = {
    "CMenuSystem::InputStandardMenu rows", 0x58096B, "80 BA F6 03 00 00 01"};

}  // namespace game
