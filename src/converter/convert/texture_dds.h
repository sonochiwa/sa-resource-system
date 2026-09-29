#pragma once

#include "converter/convert/texture_library.h"
#include "texture/dds_file.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// The DDS each converted DXT texture carries next to its PNG (format.md
// 13.1), so the loader builds the vanilla raster from the content alone.
namespace convert {

// The DXT raster of a Direct3D 8 or 9 native texture; false for other rasters.
bool NativeBlockImage(const TextureImage& texture, texture::BlockImage& image);

// The DDS of a texture whose PNG is png: the vanilla blocks and mip levels
// unchanged, recording the PNG's SHA-256. Empty for a raster that is not
// DXT; false when the PNG cannot be hashed.
bool ContentDds(const TextureImage& texture, const std::vector<uint8_t>& png,
                std::vector<uint8_t>& dds, std::string& error);

// Writes <name>.png into directory and, for a DXT raster, <name>.dds.
bool WriteTextureFiles(const TextureImage& texture, const std::filesystem::path& directory,
                       const std::string& name, std::string& error);

}
