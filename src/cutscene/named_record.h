#pragma once

#include "game/rw_types.h"
#include "model/clump_record.h"
#include "registry/asset.h"

#include <cstdint>
#include <string>
#include <vector>

// The clump record of a model loaded by name, planned from its glb and
// stored like the models the streaming code loads by ID. A ped asset loaded
// into a ped slot (a special character) takes the ped loader's layout; any
// other model, and a ped glb the ped loader rejects, the clump layout
// (clump_loader.h). The native file names the layout it holds.
namespace cutscene {

// Builds the model from the native record in the stream when it holds one of
// the same layout, else from the glb (the streamed copy, or the file).
// fromNative tells which; record keeps what was built. nullptr with the reason
// on failure.
game::RpClump* BuildNamedModel(const registry::Asset& asset, bool asPed, game::RwStream* stream,
                               model::ClumpRecord& record, bool& fromNative, std::string& error);

// The native file of a record built in the layout.
std::vector<uint8_t> NativeNamedRecord(bool asPed, const model::ClumpRecord& record);

// The native file planned from the glb file, off the main thread; empty when
// the glb fails.
std::vector<uint8_t> BuildNativeNamedRecord(const registry::Asset& asset, bool asPed);

}  // namespace cutscene
