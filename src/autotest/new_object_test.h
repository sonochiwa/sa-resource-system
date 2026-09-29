#pragma once

// Part of the Debug content test: the test mod's new world object, a crate
// its IPL places beside the player's start, which no COL archive names. Its
// model must have a collision model from an extra COL slot and the ground
// under it must be the crate's top, in both content test passes; the load
// pass, after loading the save, also drops the player onto the crate, where
// he must land. Every step logs a line starting with "new object test:".
namespace autotest {

// Verifies the functions the test calls; false skips it.
bool PrepareNewObjectTest();

// Runs every game frame until it returns true; the save pass needs one.
bool RunNewObjectTest(bool save);

}  // namespace autotest
