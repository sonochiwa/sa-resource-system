#pragma once

namespace object {

// Verifies the object sites and hooks CFileLoader::LoadAtomicFile, which
// the streaming code calls for objs and tobj models, so models with a
// content asset load from it. Clump models and texture dictionaries go
// through the streaming hooks (vehicle/streaming_hooks.cpp). The hook
// becomes live with core::ApplyQueuedHooks().
bool CreateObjectHooks();

}  // namespace object
