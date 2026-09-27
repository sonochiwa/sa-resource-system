#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace clothes {

// The TXD of a clothes texture: the PNG as an uncompressed 32-bit raster of
// one level (A8R8G8B8 with an alpha channel, else X8R8G8B8 with 255 in the
// unused byte), the only form the builder composites, point filter and wrap
// addressing as in player.img. Empty when the PNG cannot be decoded.
std::vector<uint8_t> BuildTextureTxd(const std::vector<uint8_t>& png, const std::string& name);

}  // namespace clothes
