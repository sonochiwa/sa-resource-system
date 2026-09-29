#pragma once

#include "texture/native_txd.h"

#include <cstdint>
#include <string>
#include <vector>

// The runtime raster of an image file (format.md 13.1, 13.2). A block
// compressed raster comes from the DDS the image carries when that DDS
// stands for the file (FitDds), else from <game>\cache\textures when an entry
// for the file's content and hints exists; otherwise the image is
// compressed and the entry written. Uncompressed rasters are built from the
// image directly.
namespace texture {

struct CacheCounters {
    int carried = 0;
    int hits = 0;
    int encoded = 0;
    int uncompressed = 0;
};

// compression is auto, none, bc1, bc2 or bc3. dds is the DDS that comes
// with the file, or nullptr. A normal map is swizzled (SwizzleNormalMap) and
// kept as DXT5 unless compression is none; it never takes a DDS, and its
// cache entries are "<hash>.bc3n.dds". False when the file cannot be decoded.
bool BuildRaster(const std::vector<uint8_t>& file, const std::vector<uint8_t>* dds,
                 const std::string& compression, bool mipmaps, NativeTexture& texture,
                 CacheCounters& counters, bool normalMap = false);

}  // namespace texture
