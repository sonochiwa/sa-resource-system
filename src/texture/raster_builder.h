#pragma once

#include "game/rw_types.h"
#include "texture/image.h"

namespace texture {

// Creates a 32-bit D3D9 texture raster through the game's RenderWare: A8R8G8B8
// when the image has alpha, else X8R8G8B8. With `mipmaps` every mip level is
// filled from box-filtered copies of the image.
game::RwRaster* CreateRaster(const RgbaImage& image, bool mipmaps);

}  // namespace texture
