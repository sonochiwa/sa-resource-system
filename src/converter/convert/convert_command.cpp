#include "converter/convert/convert_command.h"

#include "converter/convert/anim_command.h"
#include "converter/convert/asset_options.h"
#include "converter/convert/clothes_command.h"
#include "converter/convert/collision_seed.h"
#include "converter/convert/cutscene_command.h"
#include "converter/convert/object_command.h"
#include "converter/convert/ped_command.h"
#include "converter/convert/plant_command.h"
#include "converter/convert/ui_command.h"
#include "converter/convert/vehicle_command.h"

#include <cstdio>

namespace {

// Every asset category the command converts, each run when the options
// select any of its assets.
struct AssetType {
    bool (*selects)(const convert::AssetOptions& options);
    int (*convert)(const convert::AssetOptions& options);
};

const AssetType kAssetTypes[] = {
    {convert::SelectsAnimations, convert::ConvertAnimationAssets},
    {convert::SelectsPeds, convert::ConvertPedAssets},
    {convert::SelectsVehicles, convert::ConvertVehicleAssets},
    {convert::SelectsObjects, convert::ConvertObjectAssets},
    {convert::SelectsCollision, convert::SeedCollisionAssets},
    {convert::SelectsTextureSets, convert::ConvertTextureSetAssets},
    {convert::SelectsClothes, convert::ConvertClothesAssets},
    {convert::SelectsPlants, convert::ConvertPlantAssets},
    {convert::SelectsCutscenes, convert::ConvertCutsceneAssets},
};

}

int RunConvert(const std::vector<std::wstring>& args) {
    convert::AssetOptions options;
    std::string error;
    if (!convert::ParseAssetOptions(args, true, false, options, error)) {
        // The librw session redirects stderr to capture its messages, so errors go to stdout.
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const AssetType& type : kAssetTypes) {
        failures += type.selects(options) ? type.convert(options) : 0;
    }
    return failures == 0 ? 0 : 1;
}
