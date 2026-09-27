#pragma once

#include "converter/img_archive.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

// The clothes of models\player.img: its DFF items and TXD textures, and what
// shopping.dat and clothes.dat say about each item. The clothes builder finds
// both by the uppercase key of their name, so names are kept as they are.
namespace convert {

// Directories of clothes items and clothes textures below content/base.
constexpr const char* kClothesModelsDir = "clothes/models";
constexpr const char* kClothesTexturesDir = "clothes/textures";

struct ClothesUse {
    // Body parts the item fills, in the clothes.dat vocabulary.
    std::set<std::string> parts;
    // Textures shopping.dat and clothes.dat pair with the item, in file order.
    std::vector<std::string> textures;
    // The item clothes.dat CUTS gives the player in cutscenes instead.
    std::string cutsceneModel;
};

class ClothesArchive {
public:
    bool Open(const std::filesystem::path& gameDir, std::string& error);

    // Lower-case names without extension, in directory order; the first
    // entry of a name wins, as in the clothes builder's directory.
    const std::vector<std::string>& Models() const { return models; }
    const std::vector<std::string>& Textures() const { return textures; }

    // fileName is "<name>.dff" or "<name>.txd".
    bool Read(const std::string& fileName, std::vector<uint8_t>& bytes, std::string& error);

private:
    ImgArchive archive;
    std::map<std::string, size_t> entries;
    std::vector<std::string> models;
    std::vector<std::string> textures;
};

// Reads data/shopping.dat and data/clothes.dat into the uses of every item
// they name, keyed by lower-case item name. The builder's default items
// (torso, head, hands, legs, feet) fill their own part.
bool ReadClothesUses(const std::filesystem::path& gameDir,
                     std::map<std::string, ClothesUse>& uses, std::string& error);

}
