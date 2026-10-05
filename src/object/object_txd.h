#pragma once

#include "model/gltf_document.h"
#include "texture/txd_builder.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace object {

// The TXD file for a texture dictionary slot the virtual image streams
// because its models all come from object or weapon assets
// (vfs/model_binding.h): every image of their glbs (embedded or by uri), the
// files their material extras reference and the loose PNGs of their asset
// folders (weapon HUD icons), each once by name, through the texture cache
// as the texture hints ask. Empty for any other slot, and when no glb of
// the slot loads. The streaming hooks store the file, stamped with every
// member asset (vfs/model_binding.cpp).
std::vector<uint8_t> BuildObjectTxd(int32_t txdIndex);

// The glbs of the served object and weapon assets whose models use a slot,
// read from their files as parts of a shared dictionary; names
// providedElsewhere answers true for are left out. A glb that does not load
// is left out with a log line.
struct DictionaryMembers {
    std::vector<std::unique_ptr<model::GltfDocument>> documents;
    std::vector<texture::DictionaryPart> parts;
};

DictionaryMembers LoadDictionaryMembers(
    int32_t txdIndex, const std::function<bool(const std::string&)>& providedElsewhere);

}  // namespace object
