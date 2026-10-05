#pragma once

#include "game/rw_types.h"
#include "registry/asset.h"

#include <cstdint>
#include <vector>

namespace object {

// The served object, clump or weapon asset of the active content that owns
// the model ID, or nullptr.
const registry::Asset* ServedObject(int32_t modelId);

// Both loaders plan a clump record (model/clump_record.h) from the glb, which
// they read from the stream when the streaming code has read it there and
// from its file otherwise, and store it (native/native_store.h). When the
// stream holds the native record, planned for the same model info type and
// damageable flag, the model is built from it without the glb.

// Loads an objs or tobj model from its asset instead of the DFF, as
// CFileLoader::LoadAtomicFile would: the model's atomic and, for damageable
// models, the damaged atomic are built (2dfx, breakable fragments, night
// colours, pipeline, UV animations included) and handed to the model info
// through SetRelatedModelInfoCB. The collision stays the one the COL
// archives give the model. False, with nothing changed, when the model has
// no asset or the asset fails; the caller then tries the lower layers' copies
// and the DFF.
bool LoadAtomicModel(int32_t modelId, game::RwStream* stream);

// Loads an anim or hier model or a weapon from its asset instead of the DFF:
// the frame tree and atomics are built and passed to the model info's
// SetClump, as CFileLoader::LoadClumpFile does. The engine's shared
// collision of weapons and hier clumps stays.
bool LoadClumpModel(int32_t modelId, game::RwStream* stream);

// True when the model was last built from its content asset.
bool LoadedFromAsset(int32_t modelId);

// The native file of a served object or weapon model, planned from its glb
// file off the main thread (native/background_build.h); empty for other models
// and when the glb fails.
std::vector<uint8_t> BuildNativeModel(int32_t modelId);

}  // namespace object
