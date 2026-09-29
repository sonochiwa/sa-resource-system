#pragma once

#include "autotest/dump_text.h"
#include "game/rw_types.h"

namespace autotest {

// The frame tree below the clump root: names, hierarchy IDs and exact
// matrices, then the atomics of each frame: flags, render callback and
// pipeline, the geometry's flags, counts and exact bounding sphere, its vertex
// and triangle sets (geometry_sets.h), averages over the triangle corners in
// model space and the materials in slot order with their triangle counts.
// Atomics and child frames appear in the order of the engine's lists.
Lines FrameBlock(game::RwFrame* root);

// The frame matrix of an atomic followed by its block, for atomics kept
// outside the frame tree (vehicle extras).
Lines DetachedAtomicBlock(const game::RpAtomic* atomic);

// "clump atomics <frame>,...": the frame of each atomic in the order of the
// clump's atomic list, which RpClumpRender and RpClumpForAllAtomics follow.
Lines ClumpAtomicOrder(const game::RpClump* clump);

}  // namespace autotest
