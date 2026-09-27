#pragma once

#include "game/rw_types.h"
#include "registry/content_scan.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// Models the game loads by name, not by ID: the special characters, the
// cutscene models and any mod asset marked loadedByName. The game finds them
// in the extra-objects directory, which CStreaming::LoadCdDirectory fills
// with the IMG DFFs that have no model info, and
// CStreaming::RequestSpecialModel binds the named entry and the dictionary of
// the same name to a special, cutscene or player slot.
namespace cutscene {

// Verifies the functions the named models need; the caller then marks them
// served (registry::SetNamedModelsServed). False leaves them to the IMG
// archives.
bool CreateNamedModelSupport();

// Runs in the LoadCdDirectory hook after the IMG pass: every served
// loadedByName ped or clump gets an extra-objects entry of its name bound
// to its glb in the virtual image, replacing an IMG entry of that name, and
// a texture dictionary slot of its name bound to the same glb. Returns the
// number of models bound.
size_t BindNamedModels(const registry::Content& content);

// Builds the model when its streaming resource is the glb of a named asset:
// a ped model info through the ped loader, anything else as a clump
// (format.md 6.4). False for other models, and when the glb fails (logged).
bool LoadNamedClump(game::RwStream* stream, int32_t modelId);

// The TXD file of a named asset's dictionary slot; empty for other slots.
std::vector<uint8_t> BuildNamedTxd(int32_t txdIndex);

// True when the model was last built from a named asset's glb.
bool LoadedByName(int32_t modelId);

}  // namespace cutscene
