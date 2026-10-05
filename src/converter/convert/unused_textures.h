#pragma once

#include "converter/convert/texture_binder.h"
#include "converter/convert/texture_library.h"
#include "converter/json_writer.h"

#include <string>
#include <vector>

namespace convert {

// textureSettings values (gtasa-extras.schema.json) the loaders read back as
// a RenderWare filter mode of a raster with or without mip levels, and as an
// addressing mode: the name, or the number where no name gives the value.
std::string FilterSetting(uint32_t filter, bool mipmaps);
std::string WrapSetting(uint32_t addressing);

// A setting value: a number as an integer, a name as a string.
void WriteSettingValue(JsonWriter& json, const char* key, const std::string& value);

// Model TXD textures no material uses are embedded in the glb as images of
// their own, after the others, each DXT raster with its DDS (format.md
// 13.3).
bool EmbedUnusedTextures(TextureBinder& binder,
                         const std::vector<const TextureImage*>& textures, std::string& error);

// The asset data's "textures" object: per unused texture the settings an
// image cannot carry (gtasa-extras.schema.json textureSettings), from its
// TXD entry.
void WriteUnusedTextureSettings(JsonWriter& json,
                                const std::vector<const TextureImage*>& textures);

}
