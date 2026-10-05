#pragma once

// Collision of new world objects (format.md 11). A model gets its collision
// from the streamed COL archive entry that names it; no archive names the
// models a mod adds. When the game has loaded every COL slot once, the new
// world objects still without a collision model get theirs in extra COL
// slots, one per folder of their glbs while slots are free (the pool holds
// 255), each an archive compiled from the objects' glbs and kept in the
// native store. The slots load once as the game's own do, before the IPL
// files place the objects, so the placements make up each slot's area and the
// slots stream by area like the vanilla archives.
namespace collision {

// Queues the hook on CColStore::LoadAllBoundingBoxes; live after
// core::ApplyQueuedHooks().
bool CreateNewObjectHook();

}  // namespace collision
