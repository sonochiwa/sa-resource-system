#pragma once

#include <cstdint>

namespace autotest {

bool PreparePhysicalDriveTest();
void BeginPhysicalDriveTest(uint8_t* car);
void DrivePhysicalTestPad();
void RunPhysicalDriveTest(uint8_t* car);

}
