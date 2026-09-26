#pragma once

#include "converter/convert/game_files.h"

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

// Command line of convert and verify: <gameDir> <outDir>, then options.
struct AssetOptions {
    std::filesystem::path gameDir;
    std::filesystem::path outDir;
    // Vehicle model names from --asset vehicles/<name>; empty means all vehicles.
    std::vector<std::string> vehicles;
    // Animation library names from --asset anims/<name>.
    std::vector<std::string> animations;
    // --asset anims: every animation library.
    bool allAnimations = false;
    // Ped model names from --asset peds/<name>.
    std::vector<std::string> peds;
    // --asset peds: every ped.
    bool allPeds = false;
    // At least one --asset was given; without one every asset is selected.
    bool assetsGiven = false;
    bool verify = false;
    // verify: a glb to check instead of the converted one (one asset only).
    std::filesystem::path glbOverride;
};

// args excludes the program name and the command word. allowVerify and
// allowGlb enable the --verify and --glb options.
bool ParseAssetOptions(const std::vector<std::wstring>& args, bool allowVerify, bool allowGlb,
                       AssetOptions& options, std::string& error);

// Fills options.vehicles with every vehicle when no --asset was given.
bool ResolveVehicleList(const GameFiles& files, AssetOptions& options, std::string& error);

// True when the options select any animation library, ped or vehicle.
bool SelectsAnimations(const AssetOptions& options);
bool SelectsPeds(const AssetOptions& options);
bool SelectsVehicles(const AssetOptions& options);

}
