#pragma once

#include <cstdint>

namespace autotest {

bool PrepareInteractiveVehicle();
uint8_t* SpawnInteractiveVehicle(int32_t& model);
int32_t InteractiveBonnetStatus(uint8_t* car);
float InteractiveThrottle(uint8_t* car);

}
