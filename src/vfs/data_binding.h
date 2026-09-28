#pragma once

#include "registry/content_scan.h"

#include <cstddef>

namespace vfs {

struct DataBindingCounts {
    size_t ipls = 0;
    size_t paths = 0;
    size_t collisions = 0;
    size_t recordings = 0;
    size_t scripts = 0;
};

// Binds the streamed files of maps/streaming.json in its order (the vanilla
// registration order, which saves and scripts depend on), then any further
// files under paths/, collision/, recordings/ and scripts/. A COL file binds
// to the slot the IMG pass gave its name, or to a new slot. An archive with
// entries of served world objects streams from the collision cache
// (collision/collision_cache.h). Car recordings and streamed
// scripts are registered only when their IMG archive was not loaded, since
// the game has no way to find an already registered one by name.
DataBindingCounts BindStreamedData(const registry::Content& content);

// Hooks CColStore::AddColSlot to remember each slot's name; live after
// core::ApplyQueuedHooks().
bool CreateColSlotHook();

}  // namespace vfs
