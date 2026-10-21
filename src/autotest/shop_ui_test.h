#pragma once

#include <cstdint>

namespace autotest {

bool PrepareShopUiTest();
bool ShopUiTestEnabled();
bool StageShopUiPlayer();
void LogShopUiTest(uint8_t* car);

}  // namespace autotest
