#pragma once

#include <cstdint>

// Part of the new vehicle test: compares the siren lights of a stock police
// car and of its clone. Both cars register their lights through
// CAutomobile::PreRender in the same game frames; the light number, its
// position relative to the car, its colour and size must agree in every
// frame. Every step logs a line starting with "new vehicle test:".
namespace autotest {

// Verifies the functions the check calls and hooks CCoronas::RegisterCorona;
// false skips the check.
bool PrepareSirenTest();

// Switches on the sirens of the stock car and its clone (either may be
// null, which leaves the check untested).
void StartSirenTest(uint8_t* stock, const char* stockPath, uint8_t* clone,
                    const char* clonePath);

// Runs every game frame after StartSirenTest; true once the lights are
// compared and logged.
bool RunSirenTest(int32_t frame);

}  // namespace autotest
