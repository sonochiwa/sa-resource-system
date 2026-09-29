#pragma once

#include "converter/convert/texture_library.h"
#include "converter/json_writer.h"

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

// textureSettings values (asset.schema.json) the loaders read back as a
// RenderWare filter mode of a raster with or without mip levels, and as an
// addressing mode: the name, or the number where no name gives the value.
std::string FilterSetting(uint32_t filter, bool mipmaps);
std::string WrapSetting(uint32_t addressing);

// A setting value: a number as an integer, a name as a string.
void WriteSettingValue(JsonWriter& json, const char* key, const std::string& value);

// Model TXD textures no material uses are kept as loose PNG files next to the
// glb (format.md 13.3), each DXT raster as a DDS beside its PNG.
bool WriteLooseTextures(const std::vector<const TextureImage*>& textures,
                        const std::filesystem::path& directory, std::string& error);

// The asset.json "textures" object: per loose texture the settings a PNG
// cannot carry (asset.schema.json textureSettings), from its TXD entry.
void WriteLooseTextureSettings(JsonWriter& json,
                               const std::vector<const TextureImage*>& textures);

}
