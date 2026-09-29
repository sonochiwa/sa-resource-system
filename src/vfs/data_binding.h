#pragma once

#include "registry/content_scan.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vfs {

struct DataBindingCounts {
    size_t ipls = 0;
    size_t paths = 0;
    size_t collisions = 0;
    size_t recordings = 0;
    size_t scripts = 0;
};

// Registers and binds the streamed files maps/streaming.json lists, in its
// order (the vanilla registration order, which saves and scripts depend
// on), then any further files under paths/, collision/, recordings/ and
// scripts/: IPL and COL slots, path node files, car recordings and streamed
// scripts. An archive with entries of served world objects streams from the
// collision cache (collision/collision_cache.h).
DataBindingCounts BindStreamedData(const registry::Content& content,
                                   const std::vector<std::string>& listed);

// Hooks CColStore::AddColSlot to remember each slot's name; live after
// core::ApplyQueuedHooks().
bool CreateColSlotHook();

// Adds a COL slot of that name through the hook; -1 without the hook.
int32_t AddCollisionSlot(const char* name);

}  // namespace vfs
