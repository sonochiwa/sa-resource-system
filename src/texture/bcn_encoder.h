#pragma once

#include "texture/dds_file.h"
#include "texture/image.h"

#include <cstdint>
#include <vector>

// Block compression of images the texture cache does not hold yet
// (format.md 13.2): BC1 (DXT1), BC2 (DXT3) and BC3 (DXT5), with endpoints
// fitted along the principal colour axis and refined by least squares.
namespace texture {

// The version of what the texture cache holds: the blocks EncodeLevel
// writes and the levels RasterLevels makes. The cache names its entries
// with it, so a change to either leaves the entries of the old version
// unused; texture_tests.cpp pins the output of this version, so the change
// fails there until this number and the pinned digest move on.
constexpr uint32_t kEncoderVersion = 2;

// Compresses one level. With bc1Alpha, BC1 blocks that hold a texel with
// alpha below 128 use the transparent colour for it.
std::vector<uint8_t> EncodeLevel(const RgbaImage& image, BlockFormat format, bool bc1Alpha);

// Compresses the levels of a raster (RasterLevels); BC1 uses the
// transparent colour when the image has alpha.
BlockImage EncodeLevels(const std::vector<RgbaImage>& levels, BlockFormat format);

}  // namespace texture
