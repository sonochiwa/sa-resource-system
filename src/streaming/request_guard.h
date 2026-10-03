#pragma once

#include <cstdint>

// Without IMG archives a resource the content cannot give the game has no
// file: its CStreamingInfo names none, or every layer's copy failed to
// build. CStreaming::ConvertBufferToObject (0x40C6B0) answers every failed
// conversion with RemoveModel and RequestModel of the same resource, which
// retries a read that can succeed later; for these resources nothing can
// change, so the game would read, fail and request them again, over and
// over. CStreaming::RequestModel therefore drops requests for such
// resources while content is active, logging each once; the model is not
// loaded (format.md 2.2), and validate reports the errors behind it. A
// resource that may still build is never dropped.
namespace streaming {

// Queues the RequestModel hook; live after core::ApplyQueuedHooks().
bool CreateRequestGuardHook();

// Every copy of the resource failed to build: it is not requested again.
void MarkUnavailable(int32_t streamingId, const char* what);

}  // namespace streaming
