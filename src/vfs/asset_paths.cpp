#include "vfs/asset_paths.h"

#include "vfs/logical_path.h"

namespace vfs {
namespace {

constexpr std::string_view kGlbExtension = ".glb";

struct CategoryRoot {
    std::string_view prefix;
    AssetCategory category;
};

// Longer prefixes first: the upgrade parts sit inside the vehicles folder.
constexpr CategoryRoot kRoots[] = {
    {"vehicles/upgrades/", AssetCategory::kUpgrades},
    {"cutscene/models/", AssetCategory::kCutsceneModels},
    {"clothes/models/", AssetCategory::kClothes},
    {"vehicles/", AssetCategory::kVehicles},
    {"weapons/", AssetCategory::kWeapons},
    {"objects/", AssetCategory::kObjects},
    {"anims/", AssetCategory::kAnimations},
    {"peds/", AssetCategory::kPeds},
};

constexpr std::string_view kResourceFolders[] = {
    "maps", "plants", "anim", "textures", "ui", "data", "collision", "paths",
    "recordings", "scripts", "text",
};

}  // namespace

bool IsContentFolder(std::string_view name) {
    for (const CategoryRoot& root : kRoots) {
        if (EqualsIgnoreCase(name, root.prefix.substr(0, root.prefix.find('/')))) {
            return true;
        }
    }
    for (std::string_view folder : kResourceFolders) {
        if (EqualsIgnoreCase(name, folder)) {
            return true;
        }
    }
    return false;
}

AssetCategory AssetCategoryOf(std::string_view filePath) {
    const std::string key = PathKey(filePath);
    if (key.size() <= kGlbExtension.size() ||
        key.compare(key.size() - kGlbExtension.size(), kGlbExtension.size(), kGlbExtension) !=
            0) {
        return AssetCategory::kNone;
    }
    for (const CategoryRoot& root : kRoots) {
        if (key.size() > root.prefix.size() + kGlbExtension.size() &&
            key.compare(0, root.prefix.size(), root.prefix) == 0) {
            return root.category;
        }
    }
    return AssetCategory::kNone;
}

std::string AssetPathOf(std::string_view filePath) {
    return std::string(filePath.substr(0, filePath.size() - kGlbExtension.size()));
}

}  // namespace vfs
