#pragma once

// The frame profile test of the Profile build (a Release build with
// RESOURCESYSTEM_PROFILE), selected by RESOURCESYSTEM_PROFILE_TEST naming the
// directory the results go to. It runs with content and in the vanilla mode
// (RESOURCESYSTEM_VANILLA=1) alike. The game skips to a new game (or loads the
// save of RESOURCESYSTEM_AUTOTEST_SEED_SLOT through the frontend), the mission
// scripts stay halted, the frame limiter is off, the clock holds noon and the
// weather sunny, and traffic runs at normal density. For each scene of
// RESOURCESYSTEM_PROFILE_SCENES (default: every scene of profile_scenes.h)
// the player and the camera go to its start, the test waits until the
// streaming has nothing requested, then records every frame
// (frame_recorder.h) while the camera holds the view or travels the path,
// and writes <directory>\<label>-<scene>.csv, with <label> from
// RESOURCESYSTEM_PROFILE_LABEL ("run" when unset). Then it quits. Every step
// logs a line starting with "profile:".
// The drive follows RESOURCESYSTEM_PROFILE_ROAD_ROUTE, a text file of one
// "x y z" road node per line, built from the player's own paths\nodes*.dat
// (no route ships with the plugin); without it the drive cannot run. Its
// camera stands on the collision surface nearest the route height, and the
// story's road barriers go first, as the main script's REMOVE_IPL removes
// them.
// RESOURCESYSTEM_PROFILE_CAPTURES=1 additionally saves a back-buffer PNG
// every three recording seconds and logs its synchronous cost. Unset it
// for the baseline; both cases retain the same frame-recording counters.
namespace autotest {

// Queues the hooks when the variable is set; live after
// core::ApplyQueuedHooks().
bool CreateProfileTestHooks();

}  // namespace autotest
