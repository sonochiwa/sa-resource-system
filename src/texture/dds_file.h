#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// DDS files of block-compressed textures: the DDS a PNG carries in the
// content and the entries of the texture cache (format.md 13.1, 13.2).
// Shared by the plugin and the converter.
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
    // SHA-256 of the image file the blocks were made from, as 64 lowercase
    // hex digits; empty when the file records none.
    std::string source;
};

// The format of a compression hint of bc1, bc2 or bc3; false for others.
bool BlockFormatOf(const std::string& compression, BlockFormat& format);

// Bytes of one level: 8 (BC1) or 16 bytes per 4x4 block.
size_t BlockLevelSize(BlockFormat format, int width, int height);

// The RenderWare raster format the game's Direct3D 9 TXDs give a DXT raster:
// DXT1 565, or 1555 with its transparent colour in use, DXT3 and DXT5 4444,
// plus the mipmap flag for more than one level.
uint32_t DxtRasterFormat(const BlockImage& image);

// Writes source, when it holds 64 hex digits, into the reserved header words.
std::vector<uint8_t> WriteDds(const BlockImage& image);

// False for anything but a 2D DXT1, DXT3 or DXT5 file whose levels fit.
bool ReadDds(const uint8_t* data, size_t size, BlockImage& image);

// Whether the DDS that comes with a PNG stands for it (format.md 13.1).
enum class DdsFit { kUsable, kUnreadable, kOtherSource, kOtherSize, kOtherFormat, kOtherLevels };

// Reads the DDS of a PNG file. It is usable when it records the PNG's
// SHA-256 (pngHash), has the PNG's size, the format the texture hints
// resolve to, and more than one level exactly when mipmaps is set.
DdsFit FitDds(const std::vector<uint8_t>& dds, const std::vector<uint8_t>& png,
              const std::string& pngHash, BlockFormat format, bool mipmaps, BlockImage& image);

// Why a DDS is not usable, as a clause ("it records another PNG").
const char* DdsFitReason(DdsFit fit);

}  // namespace texture
