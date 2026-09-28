#pragma once

#include <cstdint>
#include <vector>

namespace object {

// The TXD file for a texture dictionary slot the virtual image streams
// because its models all come from object or weapon assets
// (vfs/model_binding.h): every image of their glbs (embedded or by uri), the
// files their material extras reference and the loose PNGs of their asset
// folders (weapon HUD icons), each once by name, through the texture cache
// as the texture hints ask. Empty for any other slot. The streaming hooks
// cook the file, stamped with every member asset (vfs/model_binding.cpp).
std::vector<uint8_t> BuildObjectTxd(int32_t txdIndex);

}  // namespace object
