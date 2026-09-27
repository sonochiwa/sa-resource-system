#pragma once

#include "converter/convert/game_files.h"
#include "converter/convert/ped_catalog.h"
#include "converter/librw_session.h"

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

// Directory of ped assets below content/base.
constexpr const char* kPedsDir = "peds";

struct PedConversion {
    std::filesystem::path glb;
    std::filesystem::path manifest;
    // Textures of the ped's TXD that no material samples, written as PNG
    // files beside the glb so the dictionary keeps them.
    std::vector<std::string> looseTextures;
    std::vector<std::string> notes;
};

// Converts one ped into <outDir>/content/base/peds/<model>/: asset.json, the
// glb with the skinned mesh, the skeleton and the textures the materials
// sample, and PNG files for the TXD's other textures.
bool ConvertPed(GameFiles& files, LibrwSession& session, const PedSource& source,
                const std::filesystem::path& outDir, PedConversion& result, std::string& error);

// The asset directory of a ped.
std::filesystem::path PedDirectory(const std::filesystem::path& outDir, const std::string& model);

}
