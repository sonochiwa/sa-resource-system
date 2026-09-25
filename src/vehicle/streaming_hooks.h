#pragma once

namespace vehicle {

// Hooks the streaming loaders of clump models and texture dictionaries so
// vehicles with a content asset load from it. All four hooks are created or
// none is; they become live with core::ApplyQueuedHooks().
bool CreateStreamingHooks();

}  // namespace vehicle
