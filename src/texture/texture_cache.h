#pragma once

#include "texture/native_txd.h"

#include <cstdint>
#include <string>
#include <vector>

// The runtime raster of an image file (format.md 10.2, 10.3). Block
// compressed rasters come from <game>\cache\textures when an entry for the
// file's content and hints exists; otherwise the image is compressed and the
// entry written. Uncompressed rasters are built from the image directly.
namespace texture {

struct CacheCounters {
    int hits = 0;
    int encoded = 0;
    int uncompressed = 0;
};

// compression is auto, none, bc1, bc2 or bc3. A normal map is swizzled
// (SwizzleNormalMap) and kept as DXT5 unless compression is none; its cache
// entries are "<hash>.bc3n.dds". False when the file cannot be decoded.
bool BuildRaster(const std::vector<uint8_t>& file, const std::string& compression,
                 bool mipmaps, NativeTexture& texture, CacheCounters& counters,
                 bool normalMap = false);

}  // namespace texture
