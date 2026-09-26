#pragma once

#include "texture/image.h"

#include <cstdint>
#include <vector>

namespace texture {

enum class DxtFormat {
    kDxt1,
    kDxt3,
    kDxt5,
};

// Compresses an image into 4x4 blocks, rows of blocks top to bottom. Each
// block takes the two most distant colours of its pixels as end points, so
// a block decoded from a DXT texture compresses back to the same end points
// and indices. DXT1 blocks with a pixel whose alpha is below 128 use the
// three-colour mode with transparent black.
std::vector<uint8_t> CompressDxt(const RgbaImage& image, DxtFormat format);

// Bytes of one compressed mip level.
size_t DxtLevelSize(int width, int height, DxtFormat format);

}  // namespace texture
