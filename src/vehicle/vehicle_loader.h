#pragma once

#include "game/rw_types.h"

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
// for other slots and on failure.
std::vector<uint8_t> BuildTxd(int32_t txdIndex);

// True when the model was last built from its content asset.
bool LoadedFromAsset(int32_t modelId);

}  // namespace vehicle
