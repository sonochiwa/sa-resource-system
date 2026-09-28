#pragma once

#include <cstdint>

// Without IMG archives a resource the content cannot give the game has no
// file: its CStreamingInfo names none, or every layer's copy failed to
// build. A request for it would read nothing, fail to convert and be
// requested again, over and over. CStreaming::RequestModel therefore drops
// requests for such resources while content is active, logging each once;
// the model is simply not loaded.
namespace streaming {

// Queues the RequestModel hook; live after core::ApplyQueuedHooks().
bool CreateRequestGuardHook();

// Every copy of the resource failed to build: it is not requested again.
void MarkUnavailable(int32_t streamingId, const char* what);

}  // namespace streaming
