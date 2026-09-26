#pragma once

#include "converter/convert/texture_library.h"
#include "converter/json_writer.h"

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

// Model TXD textures no material uses are kept as loose PNG files next to the
// glb (format.md 2.2), with their DXT rasters seeded into the texture cache.
bool WriteLooseTextures(const std::vector<const TextureImage*>& textures,
                        const std::filesystem::path& directory,
                        const std::filesystem::path& cacheDirectory, std::string& error);

// The asset.json "textures" object: per loose texture the settings a PNG
// cannot carry (asset.schema.json textureSettings), from its TXD entry.
void WriteLooseTextureSettings(JsonWriter& json,
                               const std::vector<const TextureImage*>& textures);

}
