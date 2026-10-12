#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// Which files of the content are assets (format.md 3): a glb file in one of
// the category folders is one asset, whose path is the glb's logical path
// without ".glb". The folder decides the asset's family.
namespace vfs {

enum class AssetCategory : uint8_t {
    kNone,
    kVehicles,
    kUpgrades,
    kPeds,
    kClothes,
    kAnimations,
    kWeapons,
    kObjects,
    kCutsceneModels,
};

// Top-level content folders, including folders of plain resource files.
bool IsContentFolder(std::string_view name);

// The category of a file's logical path ("vehicles/infernus.glb"), kNone for
// a file that is no asset glb.
AssetCategory AssetCategoryOf(std::string_view filePath);

// The asset path of an asset glb's logical path: the path without ".glb".
std::string AssetPathOf(std::string_view filePath);

}  // namespace vfs
