#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// DDS files of block-compressed textures: the container of the texture cache
// (format.md 10.3). Shared by the plugin and the converter.
namespace texture {

enum class BlockFormat { kBc1, kBc2, kBc3 };

struct BlockImage {
    BlockFormat format = BlockFormat::kBc1;
    // BC1 only: blocks use the transparent colour (DDPF_ALPHAPIXELS).
    bool alpha = false;
    int width = 0;
    int height = 0;
    // Mip levels, largest first, each max(1, size >> level) texels wide.
    std::vector<std::vector<uint8_t>> levels;
};

// Bytes of one level: 8 (BC1) or 16 bytes per 4x4 block.
size_t BlockLevelSize(BlockFormat format, int width, int height);

// The RenderWare raster format the game's Direct3D 9 TXDs give a DXT raster:
// DXT1 565, or 1555 with its transparent colour in use, DXT3 and DXT5 4444,
// plus the mipmap flag for more than one level.
uint32_t DxtRasterFormat(const BlockImage& image);

std::vector<uint8_t> WriteDds(const BlockImage& image);

// False for anything but a 2D DXT1, DXT3 or DXT5 file whose levels fit.
bool ReadDds(const uint8_t* data, size_t size, BlockImage& image);

}  // namespace texture
