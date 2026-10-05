#pragma once

#include "ui/texture_sets.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ui {

// The TXD file of a texture folder, in the form CTxdStore::LoadTxd reads:
// one texture per PNG, named like the file, its raster built by the texture
// cache from the manifest's compression and mipmaps, its filter and
// addressing from filter, wrapU and wrapV (gtasa-extras.schema.json
// textureSettings: the texture's entry over defaults over the built-in
// values auto, no mipmaps, linear, repeat). A folder without PNG files is
// an empty dictionary, as some vanilla TXDs are. Empty when no PNG decodes.
std::vector<uint8_t> BuildSetDictionary(const TextureSet& set);

// The store name and stamp of a folder's native dictionary.
std::string SetNativeName(const TextureSet& set);
uint64_t SetNativeStamp(const TextureSet& set);

// The TXD file of a folder: its native copy when that is current, else built
// and then stored. The TXD starts at payloadOffset. False when it does not
// build.
bool ReadSetDictionary(const TextureSet& set, std::vector<uint8_t>& bytes,
                       size_t& payloadOffset);

}  // namespace ui
