#pragma once

#include "converter/convert/texture_library.h"
#include "converter/convert/ui_sources.h"

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

struct TextureSetConversion {
    std::filesystem::path directory;
    size_t textures = 0;
    // Textures of the dictionary that the folder does not carry, and why.
    std::vector<std::string> notes;
};

// The dictionary texture the engine finds under each name: of textures whose
// names differ only in case, RwTexDictionaryFindNamedTexture meets the one
// read last first, since a dictionary adds each texture at the head of its
// list.
std::vector<const TextureImage*> FoundTextures(const TextureDictionary& dictionary);

// Writes the dictionary as <outDir>/content/base/<folder>: one PNG per
// texture named like it, an asset.json of type textureSet with the vanilla
// dictionary's path and the settings a PNG cannot carry (format.md 10.2),
// and the DXT rasters seeded into the texture cache (format.md 10.3).
// Earlier PNG files of the folder are removed first.
bool WriteTextureSet(const TextureSetSource& source, const TextureDictionary& dictionary,
                     const std::filesystem::path& outDir, TextureSetConversion& result,
                     std::string& error);

}
