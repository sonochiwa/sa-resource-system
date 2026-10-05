#pragma once

namespace streaming {

// Hooks the streaming loaders of clump models and texture dictionaries so
// vehicles and peds with a content asset load from it. All four hooks are
// created or none is; they become live with core::ApplyQueuedHooks().
bool CreateStreamingHooks();

// Leaves the native files to the loaders on the main thread: the autotests
// write their dumps to the log, which the background builder's messages
// would break up.
void DisableBackgroundBuild();

}  // namespace streaming
