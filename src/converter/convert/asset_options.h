#pragma once

#include <cstdint>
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
    // World object and weapon model names from --asset objects/<name> and
    // --asset weapons/<name>.
    std::vector<std::string> objects;
    std::vector<std::string> weapons;
    // --asset objects and --asset weapons: every one of them.
    bool allObjects = false;
    bool allWeapons = false;
    // Vehicle upgrade part names from --asset upgrades/<name>; --asset
    // upgrades: every upgrade part of veh_mods.ide.
    std::vector<std::string> upgrades;
    bool allUpgrades = false;
    // COL archive names from --asset collision/<name>; --asset collision: every
    // archive. Selects the collision cache seed (collision_seed.h).
    std::vector<std::string> collisionArchives;
    bool allCollision = false;
    // --shard <i>/<n>: objects and weapons of every n-th texture dictionary,
    // starting at the i-th, so n processes can share the work.
    uint32_t shard = 0;
    uint32_t shards = 1;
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
    // Grass model names from --asset plants/<name> (grass0_1, ...); --asset
    // plants: every DFF of models\grass.
    std::vector<std::string> plants;
    bool allPlants = false;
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
// True when the options select any world object, weapon or upgrade part.
bool SelectsObjects(const AssetOptions& options);
// True when the options select the collision cache seed.
bool SelectsCollision(const AssetOptions& options);
// True when the options select any grass model.
bool SelectsPlants(const AssetOptions& options);
// True when the options select any cutscene model or cutscene.
bool SelectsCutscenes(const AssetOptions& options);

}
