#pragma once

#include "texture/dds_file.h"
#include "texture/image.h"

#include <cstdint>
#include <string>
#include <vector>

// Direct3D 9 TXD files built in memory, so the game's own TXD reader creates
// the rasters and textures exactly as it does for the IMG archives.
namespace texture {

struct NativeTexture {
    std::string name;
    // Filter mode (low byte) and U/V addressing (next two nibbles).
    uint32_t filterAddressing = 0;
    // RenderWare raster format: pixel format and the mipmap flag.
    uint32_t rasterFormat = 0;
    uint32_t direct3dFormat = 0;
    int width = 0;
    int height = 0;
    uint8_t depth = 0;
    bool alpha = false;
    bool compressed = false;
    std::vector<std::vector<uint8_t>> levels;
};

// A 32-bit raster: A8R8G8B8 when the image has alpha, else X8R8G8B8. With
// mipmaps every level down to 1x1 is box-filtered from the one above.
NativeTexture UncompressedTexture(const RgbaImage& image, bool mipmaps);

// A DXT raster with the stored levels. The raster format follows the
// Direct3D 9 TXDs of the game: DXT1 is 565, or 1555 with its transparent
// colour in use, DXT3 and DXT5 are 4444.
NativeTexture CompressedTexture(const BlockImage& image);

// The TXD file of the textures, as CTxdStore::LoadTxd reads it.
std::vector<uint8_t> WriteTxd(const std::vector<NativeTexture>& textures);

}  // namespace texture
