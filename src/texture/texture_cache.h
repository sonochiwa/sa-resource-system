#pragma once

#include "texture/image.h"
#include "texture/native_txd.h"

#include <cstdint>
#include <string>
#include <vector>

// The runtime raster of an image file (format.md 13.1, 13.2). A block
// compressed raster comes from the DDS the image carries when that DDS
// stands for the file (FitDds); otherwise an image whose size is not made of
// 4x4 blocks stays uncompressed; otherwise the raster comes from the entry
// of <game>\cache\textures for the file's content and its hints when that
// entry has the expected format, size and levels, else the image is
// compressed and the entry written. The cache belongs to one build of the
// plugin (native/cache_claim.h), so an entry is always this encoder's.
// Uncompressed rasters are built from the image directly.
namespace texture {

struct CacheCounters {
    int carried = 0;
    int hits = 0;
    int encoded = 0;
    int uncompressed = 0;
};

// compression is auto, none, bc1, bc2 or bc3. dds is the DDS that comes
// with the file, or nullptr. content decides how mip levels average the
// texels (RasterLevels). A normal map is swizzled (SwizzleNormalMap) and
// kept as DXT5 unless compression is none, and never takes a DDS. False
// when the file cannot be decoded.
bool BuildRaster(const std::vector<uint8_t>& file, const std::vector<uint8_t>* dds,
                 const std::string& compression, bool mipmaps, NativeTexture& texture,
                 CacheCounters& counters, TextureContent content = TextureContent::kColour);

}  // namespace texture
