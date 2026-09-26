#pragma once

#include "autotest/dump_text.h"
#include "game/rw_types.h"

namespace autotest {

// The frame tree below a frame: names, hierarchy IDs and matrices, then the
// atomics of each frame. Children are sorted, so creation order does not show.
Lines FrameBlock(game::RwFrame* frame);

// An atomic's flags, render callback and pipeline, its geometry's flags and
// counts, averages over the triangle corners (independent of how vertices
// are shared) and its materials with their triangle counts.
Lines AtomicBlock(const game::RpAtomic* atomic);

// The frame matrix of an atomic followed by its block, for atomics kept
// outside the frame tree (vehicle extras).
Lines DetachedAtomicBlock(const game::RpAtomic* atomic);

}  // namespace autotest
