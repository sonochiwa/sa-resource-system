#pragma once

// Debug-build check of the virtual file system, the registry and new
// vehicles in a real game session, selected by RESOURCESYSTEM_CONTENT_TEST:
//
//   save  starts a new game, logs which archives the streaming read from,
//         runs the new world object and upgrade tests
//         (autotest/new_object_test.h, new_upgrade_test.h), then the
//         new-vehicle test (autotest/new_vehicle_test.h) on the test mod's
//         vehicles, creating car generators for them and saving to slot 8 on
//         the way, and quits;
//   load  loads slot 8 from the frontend, runs the new world object and
//         upgrade tests, checks that the car generators kept the new model
//         IDs, runs the new-vehicle test again and quits.
//
// Every step logs a line starting with "content test:".
namespace autotest {

// Queues the hooks when the variable is set; live after
// core::ApplyQueuedHooks().
bool CreateContentTestHooks();

}  // namespace autotest
