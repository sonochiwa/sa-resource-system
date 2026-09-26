#pragma once

namespace streaming {

// Hooks the streaming loaders of clump models and texture dictionaries so
// vehicles and peds with a content asset load from it. All four hooks are
// created or none is; they become live with core::ApplyQueuedHooks().
bool CreateStreamingHooks();

}  // namespace streaming
