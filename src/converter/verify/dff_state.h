#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/texture_library.h"
#include "converter/verify/model_state.h"

#include <vector>

// Vanilla DFF geometry and TXD textures described as the loader should
// rebuild them, shared by the vehicle and ped reference states.
namespace verify {

// The geometry as stored: flags, vertices (with skin weights), triangles and
// materials.
GeometryState DescribeGeometry(const convert::SourceGeometry& source,
                               const convert::SourceAtomic& atomic);

// The textures the materials name, the shared dictionary first.
void DescribeTextures(const std::vector<GeometryState>& geometries,
                      const convert::TextureDictionary& shared,
                      const convert::TextureDictionary& modelTextures,
                      std::vector<TextureState>& textures);

// The model dictionary's textures that no material resolves to (the shared
// dictionary comes first): the converter embeds them as images no material
// samples.
void DescribeUnusedTextures(const std::vector<TextureState>& used,
                            const convert::TextureDictionary& modelTextures,
                            std::vector<TextureState>& unused);

// A vanilla TXD texture as the engine holds it: the TXD's filter and
// addressing, raster format and mip levels, alpha and pixels.
TextureState DescribeTexture(const convert::TextureImage& image);

// The MatFX dual texture and bump map of a DFF material (MatFxKey).
std::string DffMatFxKey(const convert::SourceMaterial& source);

}
