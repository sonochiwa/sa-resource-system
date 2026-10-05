#pragma once

#include "game/rw_types.h"
#include "model/clump_record.h"
#include "model/gltf_document.h"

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

// Plans the clump of a ped glb: one skinned atomic with the stock frames and
// HAnim hierarchy (a special character loaded by name uses it too). False
// with the reason when the glb lacks the stock skeleton.
bool PlanPedRecord(const model::GltfDocument& document, const std::string& modelName,
                   model::ClumpRecord& record, std::string& error);

// The TXD file of a ped asset's TXD slot, built from the glb's images and the
// loose PNG files beside it; empty for other slots and on failure. The glb is
// read from its file unless the streamed copy is given.
std::vector<uint8_t> BuildTxd(int32_t txdIndex, const model::GlbView& glb);

// The native files of a ped model and of its dictionary, built off the main
// thread; empty when the slot is not a ped's or fails.
std::vector<uint8_t> BuildNativeModel(int32_t modelId);
std::vector<uint8_t> BuildNativeDictionary(int32_t txdIndex);

// True when the model was last built from its content asset.
bool LoadedFromAsset(int32_t modelId);

}  // namespace ped
