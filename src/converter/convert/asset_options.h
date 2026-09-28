#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

// Command line of convert and verify: <gameDir> <outDir>, then options.
// --asset <category> selects every asset of a category, --asset
// <category>/<name> one asset; the options may name several categories.
struct AssetOptions {
    std::filesystem::path gameDir;
    std::filesystem::path outDir;
    // Vehicle model names from --asset vehicles/<name>.
    std::vector<std::string> vehicles;
    // --asset vehicles: every vehicle.
    bool allVehicles = false;
    // Animation library names from --asset anims/<name>.
    std::vector<std::string> animations;
    // --asset anims: every animation library.
    bool allAnimations = false;
    // Ped model names from --asset peds/<name>.
    std::vector<std::string> peds;
    // --asset peds: every ped.
    bool allPeds = false;
    // Texture set names from --asset texturesets/<name>: the folder name (hud,
    // radar00, ld_beat, ...).
    std::vector<std::string> textureSets;
    // --asset texturesets: every model-less texture dictionary.
    bool allTextureSets = false;
    // Clothes item or texture names from --asset clothes/<name>.
    std::vector<std::string> clothes;
    // --asset clothes: every clothes item and texture of player.img.
    bool allClothes = false;
    // Cutscene model or cutscene names from --asset cutscenes/<name>.
    std::vector<std::string> cutscenes;
    // --asset cutscenes: every model loaded by name the ped conversion leaves
    // out, and every cutscene's data files.
    bool allCutscenes = false;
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

// True when the options select any vehicle, animation library, ped, texture
// set, clothes asset or cutscene.
bool SelectsVehicles(const AssetOptions& options);
bool SelectsAnimations(const AssetOptions& options);
bool SelectsPeds(const AssetOptions& options);
bool SelectsTextureSets(const AssetOptions& options);
bool SelectsClothes(const AssetOptions& options);
bool SelectsCutscenes(const AssetOptions& options);

}
