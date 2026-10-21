#pragma once

#include <cstdint>

namespace autotest {

bool PrepareRailTest();
uint8_t* SpawnRailTest(int32_t model);
float RailTestThrottle(uint8_t* train);
void RunRailTest(uint8_t* train);
bool FinishRailTest();

}
