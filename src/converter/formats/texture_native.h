#pragma once

#include "converter/formats/byte_reader.h"

#include <cstdint>
#include <string>
#include <vector>

// Direct3D 8 and 9 native textures of a TXD file, read byte for byte so the
// stored raster (format, mip chain, compressed blocks) can be kept unchanged.
namespace formats {

struct NativeTexture {
    // 8 for Direct3D 8, 9 for Direct3D 9.
    uint32_t platform = 0;
    // Filter mode (low byte) and U/V addressing (next two nibbles).
    uint32_t filterAddressing = 0;
    std::string name;
    std::string mask;
    // RenderWare raster format flags (pixel format, PAL4/PAL8, mipmap bits).
    uint32_t rasterFormat = 0;
    // Direct3D 9: the D3DFORMAT code or four-character code. Direct3D 8: the
    // alpha flag.
    uint32_t direct3dFormat = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    uint8_t depth = 0;
    uint8_t rasterType = 0;
    // Direct3D 9: bit 0 alpha, 1 cube map, 2 automatic mipmaps, 3 compressed.
    // Direct3D 8: the DXT number of a compressed raster.
    uint8_t flags = 0;
    std::vector<uint8_t> palette;
    std::vector<std::vector<uint8_t>> levels;
};

// Reads every native texture of a TXD file (a Texture Dictionary chunk).
ParseStatus ParseNativeTextures(ByteSpan file, std::vector<NativeTexture>& textures);

}
