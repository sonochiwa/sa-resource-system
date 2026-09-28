#pragma once

#include "game/rw_types.h"

// The PBR path of skinned atomics (peds). RenderWare's skin pipeline draws
// through its vertex shader callbacks one mesh at a time; the PBR copy of it
// keeps the game's callbacks, holds back the meshes with PBR materials and
// draws them with the skinned PBR shader when the atomic ends, with the bone
// matrices of the RenderWare skin plugin.
namespace render {

// Queues the RpSkinAtomicSetType hook that hands skinned atomics with PBR
// materials the PBR skin pipeline.
bool CreateSkinHooks();

// Gives a skinned atomic whose materials got PBR data after it was set up
// the PBR skin pipeline.
void AdoptSkinnedAtomic(game::RpAtomic* atomic);

void SetSkinPbrEnabled(bool enabled);

}  // namespace render
