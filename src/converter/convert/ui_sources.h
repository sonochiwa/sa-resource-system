#pragma once

#include "converter/convert/game_files.h"

#include <filesystem>
#include <string>
#include <vector>

// The model-less texture dictionaries the game loads by path or streams by
// slot name, and the PNG folder each one becomes (format.md 2.2, 10.2).
namespace convert {

struct TextureSetSource {
    // Selection name (--asset texturesets/<name>): the folder's last segment.
    std::string name;
    // Logical path of the folder, e.g. ui/hud.
    std::string folder;
    // The vanilla dictionary as the textureSet manifest records it: the path
    // relative to the game directory, or <archive>/<entry> for a dictionary
    // the game streams from an IMG archive (models/gta3.img/radar00.txd).
    std::string legacyTxd;
    // IMG entry name for a streamed dictionary; empty for a loose file.
    std::string imgEntry;
};

// Every source present in the game directory: the fixed engine dictionaries,
// every models/txd/*.txd, the radar tiles of gta3.img and the loose texture
// dictionaries of models/generic except vehicle.txd.
bool ListTextureSetSources(const std::filesystem::path& gameDir, const GameFiles& files,
                           std::vector<TextureSetSource>& sources, std::string& error);

bool ReadTextureSetSource(GameFiles& files, const TextureSetSource& source,
                          std::vector<uint8_t>& bytes, std::string& error);

}
