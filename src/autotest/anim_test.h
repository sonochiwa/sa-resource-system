#pragma once

// The animation autotest (RESOURCESYSTEM_AUTOTEST=anims). Every block that
// loads is dumped as it loads, ped.ifp at start-up included. In the first
// frame of the new game every other registered block is requested, loaded
// and released again, and every cutscene IFP of anim\cuts.img (without the
// archive, every cutscene of the content) is loaded and unloaded the way the
// cutscene manager does it; then the player is driven
// for twenty seconds (walk, sprint, jump) with simulated pad input before the
// game quits.
namespace autotest {

// Installs the dump of every block that loads; call before the hooks go live.
void StartAnimationTest();

// Runs once per game frame; true when the test has finished.
bool RunAnimationTestFrame();

// Overwrites the player's pad state after CPad::UpdatePads.
void DriveAnimationTestPad();

}  // namespace autotest
