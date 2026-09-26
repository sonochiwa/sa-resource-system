#pragma once

#include <cstdint>
#include <vector>

namespace object {

// The TXD file for a texture dictionary slot whose models all come from
// object or weapon assets: every image of their glbs (embedded or by uri),
// the files their material extras reference and the loose PNGs of their
// asset folders (weapon HUD icons), each once by name, through the texture
// cache as the texture hints ask. Empty when the slot has no asset model, when one of its
// models or of the models of a child slot loads from a DFF (they need the
// vanilla textures by name), or when nothing could be read.
std::vector<uint8_t> BuildObjectTxd(int32_t txdIndex);

}  // namespace object
