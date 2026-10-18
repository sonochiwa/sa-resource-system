#pragma once

#include "clothes/clothes_texture.h"

namespace clothes {

// Body variants of torso or legs must share a canvas within their family.
// Other texture names and independent families may differ. Checks headers.
bool CheckTextureSizes(const std::vector<TextureFile>& files, std::string& error);

}  // namespace clothes
