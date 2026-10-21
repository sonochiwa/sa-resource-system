#pragma once

#include <cstdint>

namespace autotest {

// Optional trailer asset for the bounded physical-drive test. The native
// tow link places it before measurement; subsequent motion uses the pad.
bool PrepareTrailerTest();
bool BeginTrailerTest(uint8_t* tractor);
bool BeginTrailerMeasurement();
void RunTrailerTest(uint8_t* tractor);
bool FinishTrailerTest();

}
