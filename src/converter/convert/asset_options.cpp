#include "converter/convert/asset_options.h"

#include "converter/ascii_text.h"
#include "converter/file_io.h"

#include <cstdlib>

namespace convert {

namespace {

// An asset category of --asset: the word that selects all of it and the
// fields that record the selection.
struct Category {
    const char* name;
    bool AssetOptions::*all;
    std::vector<std::string> AssetOptions::*names;
};

const Category kCategories[] = {
    {"vehicles", &AssetOptions::allVehicles, &AssetOptions::vehicles},
    {"anims", &AssetOptions::allAnimations, &AssetOptions::animations},
    {"peds", &AssetOptions::allPeds, &AssetOptions::peds},
    {"texturesets", &AssetOptions::allTextureSets, &AssetOptions::textureSets},
    {"clothes", &AssetOptions::allClothes, &AssetOptions::clothes},
    {"objects", &AssetOptions::allObjects, &AssetOptions::objects},
    {"weapons", &AssetOptions::allWeapons, &AssetOptions::weapons},
    {"upgrades", &AssetOptions::allUpgrades, &AssetOptions::upgrades},
    {"collision", &AssetOptions::allCollision, &AssetOptions::collisionArchives},
    {"plants", &AssetOptions::allPlants, &AssetOptions::plants},
    {"cutscenes", &AssetOptions::allCutscenes, &AssetOptions::cutscenes},
};

bool ParseShard(const std::string& text, AssetOptions& options) {
    const size_t slash = text.find('/');
    if (slash == std::string::npos) {
        return false;
    }
    options.shard = static_cast<uint32_t>(std::strtoul(text.c_str(), nullptr, 10));
    options.shards = static_cast<uint32_t>(std::strtoul(text.c_str() + slash + 1, nullptr, 10));
    return options.shards > 0 && options.shard < options.shards;
}

bool AddAsset(const std::string& path, AssetOptions& options, std::string& error) {
    options.assetsGiven = true;
    std::string accepted;
    for (const Category& category : kCategories) {
        const std::string prefix = std::string(category.name) + "/";
        if (path == category.name) {
            options.*category.all = true;
            return true;
        }
        if (path.compare(0, prefix.size(), prefix) == 0 && path.size() > prefix.size() &&
            path.find('/', prefix.size()) == std::string::npos) {
            (options.*category.names).push_back(ToLowerAscii(path.substr(prefix.size())));
            return true;
        }
        accepted += (accepted.empty() ? "" : ", ") + std::string(category.name) + ", " +
                    category.name + "/<name>";
    }
    error = "unsupported asset path '" + path + "'; this build converts " + accepted;
    return false;
}

}

bool ParseAssetOptions(const std::vector<std::wstring>& args, bool allowVerify, bool allowGlb,
                       AssetOptions& options, std::string& error) {
    if (args.size() < 2) {
        error = "missing <gameDir> <outDir>";
        return false;
    }
    options.gameDir = args[0];
    options.outDir = args[1];
    for (size_t i = 2; i < args.size(); ++i) {
        const std::wstring& option = args[i];
        const bool hasValue = i + 1 < args.size();
        if (option == L"--asset" && hasValue) {
            if (!AddAsset(PathToUtf8(args[++i]), options, error)) {
                return false;
            }
        } else if (option == L"--shard" && hasValue) {
            if (!ParseShard(PathToUtf8(args[++i]), options)) {
                error = "--shard needs <i>/<n> with i < n";
                return false;
            }
        } else if (option == L"--glb" && allowGlb && hasValue) {
            options.glbOverride = args[++i];
        } else if (option == L"--verify" && allowVerify) {
            options.verify = true;
        } else {
            error = "unknown or incomplete option '" + PathToUtf8(option) + "'";
            return false;
        }
    }
    size_t named = 0;
    bool wholeCategory = false;
    for (const Category& category : kCategories) {
        named += (options.*category.names).size();
        wholeCategory = wholeCategory || options.*category.all;
    }
    if (!options.glbOverride.empty() && (named != 1 || wholeCategory)) {
        error = "--glb needs exactly one --asset <category>/<name>";
        return false;
    }
    return true;
}

bool SelectsVehicles(const AssetOptions& options) {
    return !options.assetsGiven || options.allVehicles || !options.vehicles.empty();
}

bool SelectsAnimations(const AssetOptions& options) {
    return !options.assetsGiven || options.allAnimations || !options.animations.empty();
}

bool SelectsPeds(const AssetOptions& options) {
    return !options.assetsGiven || options.allPeds || !options.peds.empty();
}

bool SelectsTextureSets(const AssetOptions& options) {
    return !options.assetsGiven || options.allTextureSets || !options.textureSets.empty();
}

bool SelectsClothes(const AssetOptions& options) {
    return !options.assetsGiven || options.allClothes || !options.clothes.empty();
}

bool SelectsObjects(const AssetOptions& options) {
    return !options.assetsGiven || options.allObjects || options.allWeapons ||
           options.allUpgrades || !options.objects.empty() || !options.weapons.empty() ||
           !options.upgrades.empty();
}

bool SelectsCollision(const AssetOptions& options) {
    return !options.assetsGiven || options.allCollision || !options.collisionArchives.empty();
}

bool SelectsPlants(const AssetOptions& options) {
    return !options.assetsGiven || options.allPlants || !options.plants.empty();
}

bool SelectsCutscenes(const AssetOptions& options) {
    return !options.assetsGiven || options.allCutscenes || !options.cutscenes.empty();
}

}
