#pragma once

#include "converter/convert/game_files.h"
#include "converter/convert/texture_library.h"
#include "converter/librw_session.h"

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

// Output locations of converted base content, relative to the output directory.
constexpr const char* kBaseContentDir = "content/base";
constexpr const char* kVehiclesDir = "vehicles";
constexpr const char* kSharedVehicleTexturesDir = "textures/shared/vehicle";
// Shared textures as seen from content/base/vehicles/<model>/<model>.glb.
constexpr const char* kSharedVehicleTextureUri = "../../textures/shared/vehicle/";
// The texture cache the converter seeds with vanilla rasters (format.md 10.3).
constexpr const char* kTextureCacheDir = "cache/textures";

struct VehicleConversion {
    std::filesystem::path glb;
    std::filesystem::path manifest;
    // Changes to the vanilla structure and data the format does not carry.
    std::vector<std::string> notes;
};

// Converts one vehicle (model name from vehicles.ide) into
// <outDir>/content/base/vehicles/<model>/{asset.json, <model>.glb}.
bool ConvertVehicle(GameFiles& files, LibrwSession& session, const TextureDictionary& shared,
                    const std::string& model, const std::filesystem::path& outDir,
                    VehicleConversion& result, std::string& error);

// Writes every vehicle.txd texture to <outDir>/content/base/textures/shared/vehicle
// and seeds the texture cache with its DXT rasters.
bool WriteSharedVehicleTextures(const TextureDictionary& shared,
                                const std::filesystem::path& outDir, std::string& error);

bool LoadSharedVehicleTextures(GameFiles& files, LibrwSession& session,
                               TextureDictionary& shared, std::string& error);

}
