#pragma once

#include "converter/verify/ped_state.h"
#include "converter/verify/state_compare.h"

namespace verify {

// Compares a ped glb read back with the vanilla ped: frames, geometry and
// textures as for vehicles, then the hierarchy and the skin. Differences the
// engine cannot see are explained instead:
// - the atomic on another frame: skinning cancels the atomic's frame, which
//   only places the geometry's bounding sphere;
// - the mesh bound in another space (an editor bakes it into the armature's
//   space): vertices and inverse bind matrices that differ by one transform
//   skin to the same place, and the engine reads bone positions from the
//   inverse bind matrices only relative to each other;
// - weights that match once influences of 1e-4 or less are dropped and the
//   rest divided by their sum (Blender's exporter drops such influences,
//   CClumpModelInfo::SetClump normalises at load);
// - degenerate triangles, which cover no pixel and Blender drops;
// - the point mip filter where the TXD has the point filter, on a raster with
//   one level (Blender exports Closest as NEAREST_MIPMAP_NEAREST).
CompareReport ComparePeds(const PedState& reference, const PedState& converted);

}
