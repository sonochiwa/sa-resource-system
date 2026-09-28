#pragma once

#include "registry/content_scan.h"

// Vehicle data the game keeps per vanilla model ID, extended for vehicles
// with new IDs: the audio settings table moves to plugin memory with an
// entry per new vehicle, copied from the vanilla vehicle its basedOn chain
// ends at (silent without one), and the two checks that stop at ID 630
// (car generators, paintjob dictionaries) accept every model ID.
namespace limits {

// Runs once the registry's model infos exist, before any vehicle is
// created. Does nothing when no vehicle has a new ID.
void ExtendVehicleTables(const registry::Content& content);

}  // namespace limits
