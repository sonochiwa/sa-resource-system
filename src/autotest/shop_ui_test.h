#pragma once

#include <cstdint>

namespace autotest {

bool PrepareShopUiTest();
bool ShopUiTestEnabled();
bool StageShopUiPlayer();
bool StageShopUiCar(uint8_t* car);
void LogShopUiTest(uint8_t* car);

}  // namespace autotest
