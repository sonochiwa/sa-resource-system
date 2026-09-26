#pragma once

// CDarkel::RegisteredKills counts killed peds and destroyed vehicles by
// model ID in an int16[800][2] table; any model from 800 up wrote past it.
// The two counting instructions now call into plugin code that counts IDs
// below 800 in the game's table and higher ones in a plugin table, and the
// query, reset and total functions read both.
namespace limits {

// Patches the counters and queues the three entry hooks (live after
// core::ApplyQueuedHooks()). Nothing is changed unless every site matches.
bool CreateKillCounterPatches();

}  // namespace limits
