#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace clothes {

struct TextureFile {
    std::string name;
    std::vector<uint8_t> png;
};

// The TXD of a clothes texture folder, textures in the given order: each PNG
// as an uncompressed 32-bit raster of one level (A8R8G8B8 with an alpha
// channel, else X8R8G8B8 with 255 in the unused byte), the only form the
// builder composites, point filter and wrap addressing as in player.img.
// Names have at most 31 characters (the index leaves longer ones out).
// Empty with an error when decoding fails or dictionary dimensions differ.
std::vector<uint8_t> BuildTextureTxd(const std::vector<TextureFile>& files, std::string& error);

}  // namespace clothes
