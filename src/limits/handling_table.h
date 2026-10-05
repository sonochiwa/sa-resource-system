#pragma once

#include "game/handling_types.h"

#include <cstdint>

// Handling records of new vehicles live in plugin memory under handling IDs
// 210-255, past the four full arrays of cHandlingDataMgr, which stay where
// they are; only a vanilla vehicle's handling data changes their records. The
// game indexes those arrays by handling ID at 16 sites and reaches bike
// records at two more; each such instruction calls into plugin code that
// returns the vanilla offset for IDs below 210 and the plugin record above.
// GetFlyingPointer, GetBoatPointer and the mod garage check (relocated by
// Hoodlum) are hooked at their entries.
namespace limits {

struct HandlingSet {
    game::HandlingRecord car;
    game::BikeHandlingRecord bike;
    game::FlyingHandlingRecord flying;
    game::BoatHandlingRecord boat;
    bool hasBike = false;
    bool hasFlying = false;
    bool hasBoat = false;
};

// Verifies every site and queues the entry hooks (live after
// core::ApplyQueuedHooks()); all or none. Nothing is patched yet.
bool CreateHandlingHooks();

// Stores a set under the next free handling ID and returns that ID, or -1
// when the hooks are missing or all 46 IDs are taken. The set's records get
// the ID written into them.
int32_t AddHandlingSet(const HandlingSet& set);

// Patches the index sites once sets were added. False when a site could not
// be patched; the added IDs must then not be used.
bool ActivateHandlingSets();

// The records the game reaches for a handling ID, vanilla or added; nullptr
// when the ID has none of that kind.
const game::HandlingRecord* CarHandling(int32_t handlingId);
const game::BikeHandlingRecord* BikeHandling(int32_t handlingId);
const game::FlyingHandlingRecord* FlyingHandling(int32_t handlingId);
const game::BoatHandlingRecord* BoatHandling(int32_t handlingId);

// Writes a set over the records of a vanilla handling line (IDs below 210).
// False, writing nothing, when the set has a bike, flying or boat record the
// line has no slot for.
bool ReplaceVanillaHandling(int32_t handlingId, const HandlingSet& set);

}  // namespace limits
