#pragma once

#include "game/rw_types.h"
#include "registry/content_scan.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// Models the game loads by name, not by ID: the special characters, the
// cutscene models and any mod asset marked loadedByName. The game finds them
// in the extra-objects directory, which CStreaming::LoadCdDirectory would
// fill with the IMG DFFs that have no model info, and
// CStreaming::RequestSpecialModel binds the named entry and the dictionary of
// the same name to a special, cutscene or player slot.
namespace cutscene {

// Runs in the LoadCdDirectory hook: every served loadedByName ped or clump
// gets an extra-objects entry of its name bound to its native record or its
// glb in the virtual image, replacing an entry of that name, and a texture
// dictionary slot of its name bound to its native file or to the same glb.
// Returns the number of models bound.
size_t BindNamedModels(const registry::Content& content);

// Builds the model when its streaming resource is the native record or the
// glb of a named asset: a ped model info through the ped loader, anything
// else as a clump (format.md 9.3, named_record.h). A model built from the
// glb is stored for the next start; a glb that fails hands over to the lower
// layers' copies (format.md 2.2). False for other models, and when no copy
// builds (logged).
bool LoadNamedClump(game::RwStream* stream, int32_t modelId);

// The native record of the named model with the native store ID (-2 for the
// first), built off the main thread; empty for other IDs.
std::vector<uint8_t> BuildNativeNamedModel(int32_t nativeId);

// The TXD file of a named asset's dictionary slot; empty for other slots.
std::vector<uint8_t> BuildNamedTxd(int32_t txdIndex);

// True when the model was last built from a named asset's glb.
bool LoadedByName(int32_t modelId);

}  // namespace cutscene
