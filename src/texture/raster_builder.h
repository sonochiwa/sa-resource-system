#pragma once

#include "game/rw_types.h"
#include "texture/image.h"

namespace texture {

// Creates a 32-bit D3D9 texture raster through the game's RenderWare and
// fills every mip level from box-filtered copies of the image. `alpha`
// selects A8R8G8B8 over X8R8G8B8.
game::RwRaster* CreateRaster(const RgbaImage& image, bool alpha);

}  // namespace texture
