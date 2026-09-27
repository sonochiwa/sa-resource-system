#pragma once

#include "converter/convert/asset_options.h"
#include "converter/convert/clothes_catalog.h"

#include <string>
#include <vector>

namespace convert {

// The player.img items and textures the options select: --asset clothes
// selects all, --asset clothes/<name> the item and the texture of that name.
struct ClothesSelection {
    std::vector<std::string> items;
    std::vector<std::string> textures;
};

bool SelectClothes(const ClothesArchive& archive, const AssetOptions& options,
                   ClothesSelection& selection, std::string& error);

// convert --asset clothes: every clothes item and texture of player.img.
int ConvertClothesAssets(const AssetOptions& options);

}
