#pragma once

#include <cstdint>

namespace autotest {

bool PreparePhysicalFlightTest();
bool BeginPhysicalFlightTest(uint8_t* aircraft);
void DrivePhysicalFlightPad();
void RunPhysicalFlightTest(uint8_t* aircraft);

}
