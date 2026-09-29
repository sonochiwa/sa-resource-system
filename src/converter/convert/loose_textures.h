#pragma once

#include "converter/convert/texture_library.h"
#include "converter/json_writer.h"

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

// textureSettings names (asset.schema.json) of a RenderWare filter mode (0 is
// linear) and of an addressing mode (1 wrap, 2 mirror, 3 clamp; border
// becomes clamp, 0 repeat).
const char* FilterSettingName(uint32_t filter);
const char* WrapSettingName(uint32_t addressing);

// Model TXD textures no material uses are kept as loose PNG files next to the
// glb (format.md 13.3), each DXT raster as a DDS beside its PNG.
bool WriteLooseTextures(const std::vector<const TextureImage*>& textures,
                        const std::filesystem::path& directory, std::string& error);

// The asset.json "textures" object: per loose texture the settings a PNG
// cannot carry (asset.schema.json textureSettings), from its TXD entry.
void WriteLooseTextureSettings(JsonWriter& json,
                               const std::vector<const TextureImage*>& textures);

}
