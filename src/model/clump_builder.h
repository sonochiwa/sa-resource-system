#pragma once

#include "game/rw_types.h"
#include "model/transform.h"

#include <string>
#include <vector>

namespace model {

struct FrameSpec {
    std::string name;
    // Index of the parent in the frame list; -1 only for the first frame,
    // which becomes the clump root. Parents precede their children.
    int parent;
    // Rigid transform relative to the parent, GTA axes.
    Mat4 local;
};

struct AtomicSpec {
    int frame;
    game::RpGeometry* geometry;
    // Set when a material uses a MatFX effect, as the DFF writer marks it.
    bool matFx;
};

// Builds the frame hierarchy with node names and one atomic per spec. Takes
// over the geometry references, also on failure.
game::RpClump* CreateClump(const std::vector<FrameSpec>& frames,
                           const std::vector<AtomicSpec>& atomics);

}  // namespace model
