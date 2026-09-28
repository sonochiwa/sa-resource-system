#pragma once

#include "game/rw_types.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ped {

// Loads a ped model from its content asset instead of the DFF: builds the
// clump with the stock frames, HAnim hierarchy and skinned atomic a vanilla
// ped DFF gives, and hands it to CPedModelInfo::SetClump. Returns false with
// the stream untouched when the model has no asset or the asset fails, so the
// caller can load the DFF as usual.
bool LoadClump(game::RwStream* stream, int32_t modelId);

// Builds a ped glb for a ped model info (a special character loaded by name)
// and hands it to SetClump. False with the reason when the glb does not load
// or lacks the stock skeleton.
bool LoadPedClump(const std::wstring& glbPath, const std::string& modelName, int32_t modelId,
                  std::string& error);

// The TXD file of a ped asset's TXD slot, built from the glb's images and the
// loose PNG files beside it; empty for other slots and on failure.
std::vector<uint8_t> BuildTxd(int32_t txdIndex);

// True when the model was last built from its content asset.
bool LoadedFromAsset(int32_t modelId);

}  // namespace ped
