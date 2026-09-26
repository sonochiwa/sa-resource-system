#pragma once

#include "converter/convert/texture_library.h"
#include "texture/dds_file.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace convert {

// The DXT raster of a Direct3D 8 or 9 native texture as a cache entry; false
// for other rasters.
bool NativeBlockImage(const TextureImage& texture, texture::BlockImage& image);

// Seeds the texture cache (format.md 10.3) with the vanilla raster of a DXT
// texture under the key of the PNG written for it, so the loader uses the
// vanilla blocks and mip levels unchanged. Other rasters need no entry.
bool SeedTextureCache(const TextureImage& texture, const std::vector<uint8_t>& png,
                      const std::filesystem::path& cacheDirectory, std::string& error);

}
