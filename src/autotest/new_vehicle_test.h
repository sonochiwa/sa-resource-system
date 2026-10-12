#pragma once

#include <cstdint>

// Part of the Debug content test: the behaviour of the new vehicles of the
// test mod. A police car clone (basedOn copcarla) must count as law
// enforcement, use a siren and light its siren lamps like copcarla, and
// drive on its own handling record; a boat clone must float and drive under
// player control; a plane clone
// with the player at the controls, full throttle held, must stay in the
// air. Every step logs a line starting with "new vehicle test:".
namespace autotest {

// Verifies the functions the test calls; false skips it.
bool PrepareNewVehicleTest();

// Runs every game frame from the content test's spawn frame on; true once
// the test has finished.
bool RunNewVehicleTest(int32_t frame);

// Holds boat/plane throttle after CPad::UpdatePads, and steers the plane.
void DriveNewVehiclePad();

}  // namespace autotest
