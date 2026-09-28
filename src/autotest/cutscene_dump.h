#pragma once

#include <cstdint>

namespace autotest {

// Writes what the cutscene manager holds for the loaded cutscene between
// "--- cutscene begin: <name> ---" and "--- cutscene end ---": the offset,
// the objects with their models and animations, texts, uncompressed
// animations, attachments, removed objects, particle effects, whether the
// animations and camera paths loaded, and per camera path its length and a
// hash of its floats. The file sources go on a line of their own, which
// differs between the passes by design.
void DumpCutscene(const char* name);

// The model dump of autotest/ped_dump.h (frames, bones, hierarchy, skin,
// dictionary) followed by the Pipeline Set plugin value of every atomic.
// `label` names the dump for the comparison.
void DumpNamedModel(const char* label, int32_t modelId);

}  // namespace autotest
