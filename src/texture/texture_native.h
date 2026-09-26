#pragma once

#include "texture/image.h"

#include <cstdint>
#include <string>
#include <vector>

namespace texture {

enum class RasterEncoding {
    kDxt1,
    kDxt3,
    kDxt5,
    k8888,
    k888,
};

struct NativeTextureSpec {
    std::string name;
    uint32_t filterAddressing = 0;
    RasterEncoding encoding = RasterEncoding::k888;
    bool mipmaps = true;
    const RgbaImage* image = nullptr;
};

// The raster encoding of a texture hint (format.md 10.2): bc1, bc2 and bc3
// are DXT1, DXT3 and DXT5; none keeps 32 bits (8888 with alpha, 888
// without); auto is DXT1 without alpha and DXT5 with alpha.
RasterEncoding EncodingForHint(const std::string& compression, bool alpha);

// A TXD file: a Texture Dictionary chunk of Direct3D 9 texture natives laid
// out as the game's own TXDs are, so the game's dictionary reader builds the
// rasters. Mip levels down to 1x1 are generated with a box filter.
std::vector<uint8_t> WriteNativeDictionary(const std::vector<NativeTextureSpec>& textures);

}  // namespace texture
