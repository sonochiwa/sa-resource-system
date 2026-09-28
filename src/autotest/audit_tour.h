#pragma once

// The session of the file audit (autotest/file_audit.h). With
// RESOURCESYSTEM_FILE_AUDIT=tour the game skips its movies and menu, starts
// a new game with the mission scripts halted, saves to slot 8, walks the
// player through places all over the map, visits a clothes shop and rebuilds
// the player in several outfits there, plays a few cutscenes, drives a car
// through the places, then logs the audit summary and quits. With "load" it loads slot 8 from the
// frontend instead of starting a new game and takes a shorter tour. Every
// step logs a line starting with "audit tour:".
namespace autotest {

// Queues the hooks when the variable asks for a session; live after
// core::ApplyQueuedHooks().
bool CreateAuditTourHooks();

}  // namespace autotest
