#pragma once

#include "converter/convert/game_files.h"
#include "converter/convert/ped_catalog.h"
#include "converter/librw_session.h"

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

// Directory of ped assets below content.
constexpr const char* kPedsDir = "peds";

struct PedConversion {
    std::filesystem::path glb;
    // Textures of the ped's TXD that no material samples, embedded as images
    // of their own so the dictionary keeps them.
    std::vector<std::string> unusedTextures;
    std::vector<std::string> notes;
};

// Converts one ped into <outDir>/content/peds/<model>.glb: the skinned
// mesh, the skeleton, the textures the materials sample, the TXD's other
// textures and the asset data.
bool ConvertPed(GameFiles& files, LibrwSession& session, const PedSource& source,
                const std::filesystem::path& outDir, PedConversion& result, std::string& error);

// The glb of a ped.
std::filesystem::path PedGlbPath(const std::filesystem::path& outDir, const std::string& model);

}
