#pragma once

#include "game/rw_types.h"

#include <cstdint>

namespace vehicle {

// Loads a vehicle model from its content asset instead of the DFF: builds
// the clump from the glb, takes only the collision from the DFF stream and
// hands the clump to CVehicleModelInfo::SetClump. Returns false with the
// stream untouched when the model has no asset or the asset fails, so the
// caller can load the DFF as usual.
bool LoadClump(game::RwStream* stream, int32_t modelId);

// The texture dictionary for a TXD slot that belongs to a vehicle asset,
// built from the asset's images, or nullptr.
game::RwTexDictionary* BuildTxd(int32_t txdIndex);

// True when the model was last built from its content asset.
bool LoadedFromAsset(int32_t modelId);

}  // namespace vehicle
