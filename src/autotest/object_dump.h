#pragma once

#include <cstdint>

namespace autotest {

// Writes a loaded world object or weapon model to the log between "--- dump
// begin: model <id> ---" and "--- dump end ---": for objs and tobj the
// model's atomic and damaged atomic with their pipeline ID, night colour and
// breakable summaries and UV animation flags, for clump models the frame
// tree with its atomics; then every 2dfx entry field by field, the
// collision model and the texture dictionary. source is "glb" or "dff".
void DumpObjectModel(int32_t modelId, const char* source);

}  // namespace autotest
