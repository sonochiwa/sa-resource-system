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
    std::filesystem::path manifest;
    // The texture folder.
    std::filesystem::path png;
    std::vector<std::string> notes;
};

// Converts one player.img DFF into <outDir>/content/base/clothes/models/<item>/:
// the glb with its three body-shape meshes and a clothing asset.json.
bool ConvertClothesItem(ClothesArchive& archive, LibrwSession& session, const std::string& item,
                        const ClothesUse& use, const std::filesystem::path& outDir,
                        ClothesConversion& result, std::string& error);

// Converts one player.img TXD into the folder
// <outDir>/content/base/clothes/textures/<name>/: a PNG file per texture under
// its texture name. The builder reads a dictionary's first texture, and the
// body textures (torso, torso_fat, torso_ripped, legs..., face) by name.
bool ConvertClothesTexture(ClothesArchive& archive, LibrwSession& session,
                           const std::string& name, const std::filesystem::path& outDir,
                           ClothesConversion& result, std::string& error);

// The manifest of an item: type clothing and, for reference, what shopping.dat
// and clothes.dat say about it.
std::string BuildClothesManifest(const ClothesUse& use);

std::filesystem::path ClothesItemDirectory(const std::filesystem::path& outDir,
                                           const std::string& item);
std::filesystem::path ClothesTextureDirectory(const std::filesystem::path& outDir,
                                              const std::string& name);

// Reads a clothes TXD; fails when it has no texture.
bool ReadClothesTexture(ClothesArchive& archive, LibrwSession& session, const std::string& name,
                        TextureDictionary& dictionary, std::string& error);

}
