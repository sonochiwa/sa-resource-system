#pragma once

#include "registry/content_scan.h"

#include <cstddef>

// A game without IMG archives. CStreaming::InitImageList would open
// models\gta3.img and gta_int.img; with content it only clears the image
// list, so LoadCdDirectory finds no directory to read. The registrations
// the directories made are then made from maps/streaming.json in their
// vanilla order: texture dictionary slots (and the vehicle remap slots
// CVehicleModelInfo::AssignRemapTxd derives from their names) and
// animation blocks; the streamed files follow in vfs/data_binding.h.
namespace vfs {

// Queues the InitImageList hook; live after core::ApplyQueuedHooks().
bool CreateImageListHook();

struct OrderCounts {
    size_t dictionaries = 0;
    size_t newDictionaries = 0;
    size_t animationBlocks = 0;
};

// Registers the texture dictionaries and animation blocks of
// maps/streaming.json in its order; runs where LoadCdDirectory would have.
OrderCounts RegisterStreamingOrder(const registry::Content& content);

}  // namespace vfs
