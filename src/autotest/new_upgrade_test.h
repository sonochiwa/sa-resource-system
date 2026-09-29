#pragma once

// Part of the Debug content test: the test mod's new upgrade parts, a
// spoiler for the Elegy (sold by Wheel Arch Angels) and wheels in the
// Elegy's wheel set (sold by Wheel Arch Angels and TransFender). Save pass:
// with the player in a new Elegy, both garages must list them with the
// prices and names of their assets, buying them as the garage menu does
// must fit them, and the car goes into a safe house garage slot before the
// content test saves. Load pass: the stored car must list the new parts and
// come back with them fitted. Every step logs a line starting with "new
// upgrade test:".
namespace autotest {

// Verifies the functions the test calls; false skips it.
bool PrepareNewUpgradeTest();

// Runs every game frame until it returns true.
bool RunNewUpgradeTest(bool save);

}  // namespace autotest
