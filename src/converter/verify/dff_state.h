#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/texture_library.h"
#include "converter/verify/model_state.h"

#include <vector>

// Vanilla DFF geometry and textures described as the loader should rebuild
// them, shared by the vehicle and ped reference states.
namespace verify {

// The geometry as stored: flags, vertices (with skin weights), triangles and
// materials, reflection values kept only with an environment map.
GeometryState DescribeGeometry(const convert::SourceGeometry& source,
                               const convert::SourceAtomic& atomic);

// The textures the materials name, the shared dictionary first, with the
// filter of the first material that samples each.
void DescribeTextures(const std::vector<GeometryState>& geometries,
                      const convert::TextureDictionary& shared,
                      const convert::TextureDictionary& modelTextures,
                      std::vector<TextureState>& textures);

}
