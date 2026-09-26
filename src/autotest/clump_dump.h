#pragma once

#include "autotest/dump_text.h"
#include "game/rw_types.h"

namespace autotest {

// The frame tree below the clump root: names, hierarchy IDs and matrices,
// then the atomics of each frame: flags, render callback and pipeline, the
// geometry's flags and counts, averages over the triangle corners in model
// space (independent of vertex sharing and of the frame the atomic sits on)
// and the materials with their triangle counts. Children are sorted, so
// creation order does not show.
Lines FrameBlock(game::RwFrame* root);

// The frame matrix of an atomic followed by its block, for atomics kept
// outside the frame tree (vehicle extras).
Lines DetachedAtomicBlock(const game::RpAtomic* atomic);

}  // namespace autotest
