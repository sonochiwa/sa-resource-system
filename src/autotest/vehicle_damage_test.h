#pragma once

#include <cstdint>

namespace autotest {

bool PrepareVehicleDamageTest();
bool BeginVehicleDamageTest(uint8_t* vehicle);
bool RunVehicleDamageTest();

}  // namespace autotest
