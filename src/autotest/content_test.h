#pragma once

// Debug-build check of the virtual file system and the registry in a real
// game session, selected by RESOURCESYSTEM_CONTENT_TEST:
//
//   save  starts a new game, logs which archives the streaming read from,
//         spawns the test vehicles (a new vehicle added by a mod and a
//         vanilla vehicle a mod replaces), creates a car generator for the
//         new vehicle, saves to slot 8 and quits;
//   load  loads slot 8 from the frontend, checks that the car generator
//         kept the new model ID, spawns the test vehicles again and quits.
//
// Every step logs a line starting with "content test:".
namespace autotest {

// Queues the hooks when the variable is set; live after
// core::ApplyQueuedHooks().
bool CreateContentTestHooks();

}  // namespace autotest
