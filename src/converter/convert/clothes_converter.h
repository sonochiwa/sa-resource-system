#pragma once

#include "converter/convert/clothes_catalog.h"
#include "converter/convert/texture_library.h"
#include "converter/librw_session.h"

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

struct ClothesConversion {
    std::filesystem::path glb;
    // The texture folder.
    std::filesystem::path png;
    std::vector<std::string> notes;
};

// Converts one player.img DFF into <outDir>/content/clothes/models/<item>.glb:
// its three body-shape meshes and the clothing's data.
bool ConvertClothesItem(ClothesArchive& archive, LibrwSession& session, const std::string& item,
                        const ClothesUse& use, const std::filesystem::path& outDir,
                        ClothesConversion& result, std::string& error);

// Converts one player.img TXD into the folder
// <outDir>/content/clothes/textures/<name>/: a PNG file per texture under
// its texture name. The builder reads a dictionary's first texture, and the
// body textures (torso, torso_fat, torso_ripped, legs..., face) by name.
bool ConvertClothesTexture(ClothesArchive& archive, LibrwSession& session,
                           const std::string& name, const std::filesystem::path& outDir,
                           ClothesConversion& result, std::string& error);

// The asset data of an item: for reference, what shopping.dat and
// clothes.dat say about it.
std::string BuildClothesData(const ClothesUse& use);

std::filesystem::path ClothesItemGlbPath(const std::filesystem::path& outDir,
                                         const std::string& item);
std::filesystem::path ClothesTextureDirectory(const std::filesystem::path& outDir,
                                              const std::string& name);

// Reads a clothes TXD; fails when it has no texture.
bool ReadClothesTexture(ClothesArchive& archive, LibrwSession& session, const std::string& name,
                        TextureDictionary& dictionary, std::string& error);

}
