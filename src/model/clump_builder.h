#pragma once

#include "game/rw_types.h"
#include "model/transform.h"

#include <cstdint>
#include <string>
#include <vector>

namespace model {

struct FrameSpec {
    std::string name;
    // Index of the parent in the frame list; -1 only for the first frame,
    // which becomes the clump root. Parents precede their children.
    int parent;
    // Transform relative to the parent, GTA axes; scale and shear included
    // where the frame keeps them (format.md 5.2).
    Mat4 local;
    // HAnim plugin data (bone ID, and the hierarchy on its root frame) in the
    // DFF stream layout; empty for frames without it.
    std::vector<uint8_t> hanim = {};
};

struct AtomicSpec {
    int frame;
    game::RpGeometry* geometry;
    // Set when a material uses a MatFX effect, as the DFF writer marks it.
    bool matFx;
    // The geometry has a skin: the atomic gets the skin pipeline.
    bool skinned = false;
    // Pipeline Set plugin ID written before the model info sees the atomic;
    // 0 writes none (format.md 6.2).
    uint32_t pipeline = 0;
};

// Builds the frame hierarchy with node names, HAnim data and one atomic per
// spec. Takes over the geometry references, also on failure.
game::RpClump* CreateClump(const std::vector<FrameSpec>& frames,
                           const std::vector<AtomicSpec>& atomics);

}  // namespace model
