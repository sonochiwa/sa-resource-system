#pragma once

#include <cstdint>

namespace autotest {

// Writes the loaded model of a ped to the log between "dump begin" and "dump
// end" lines: the frame tree with its atomic, the HAnim bone ID of every
// frame, the hierarchy (flags, node IDs, push/pop flags and the frames the
// nodes are attached to), the skin (bone count, used bones, most influences
// per vertex, inverse bind matrices, and a hash of every vertex's position
// with its influences summed per bone), the plugin and variant of the
// atomic's pipeline (the skin type), and the model's texture dictionary.
// `source` says whether the loader built it.
void DumpPedModel(int32_t modelId, const char* source);

}  // namespace autotest
