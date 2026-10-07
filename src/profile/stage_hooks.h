#pragma once

// The hooks that time the stages of a frame (frame_recorder.h) on the main
// thread: the game functions of the main loop, the streaming conversions and
// reads, and the atomic renders that instance geometry. They pass straight
// through while nothing is recorded, and work with and without content
// (RESOURCESYSTEM_VANILLA).
namespace profile {

// Verifies the sites and queues the hooks; live after
// core::ApplyQueuedHooks(). False, with nothing queued, when a site does not
// match.
bool CreateStageHooks();

}  // namespace profile
