#pragma once

#include "game/rw_types.h"
#include "model/gltf_document.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vehicle {

// Loads a vehicle model from its content asset instead of the DFF: builds
// the clump and the collision from the glb and hands them to the model info
// as RpClumpStreamRead and CVehicleModelInfo::SetClump would. Returns false
// with the stream untouched when the model has no asset or the asset fails,
// so the caller can load the DFF as usual.
bool LoadClump(game::RwStream* stream, int32_t modelId);

// The TXD file for a TXD slot that belongs to a vehicle asset (its own
// dictionary or one of its paintjobs), built from the asset's images; empty
// for other slots and on failure. The glb is read from its file unless the
// streamed copy is given. check receives the names looked up in vehicle.txd,
// for the native dictionary.
std::vector<uint8_t> BuildTxd(int32_t txdIndex, const model::GlbView& glb,
                              std::vector<uint8_t>& check);

// True when vehicle.txd still answers the lookups of a check block as it did
// when the dictionary was built.
bool NativeDictionaryCurrent(const uint8_t* check, size_t size);

// The native files of a vehicle model and of one of its dictionaries, built
// off the main thread; empty when the slot is not a vehicle's or fails.
std::vector<uint8_t> BuildNativeModel(int32_t modelId);
std::vector<uint8_t> BuildNativeDictionary(int32_t txdIndex);

// True when the model was last built from its content asset.
bool LoadedFromAsset(int32_t modelId);

}  // namespace vehicle
