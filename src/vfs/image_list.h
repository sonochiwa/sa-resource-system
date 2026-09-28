#pragma once

#include "registry/content_scan.h"
#include "vfs/streaming_order.h"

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

// Reads maps/streaming.json of the highest layer that has it. False, logged
// as an error, when none has a usable one.
bool ReadStreamingOrder(const registry::Content& content, StreamingOrder& order);

// Registers the texture dictionaries and animation blocks of the order;
// runs where LoadCdDirectory would have read the IMG directories.
OrderCounts RegisterStreamingOrder(const StreamingOrder& order);

}  // namespace vfs
