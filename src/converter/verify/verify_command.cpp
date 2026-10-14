#include "converter/verify/verify_command.h"

#include "converter/convert/asset_options.h"
#include "converter/convert/object_command.h"
#include "converter/verify/anim_verifier.h"
#include "converter/verify/clothes_verifier.h"
#include "converter/verify/cutscene_verifier.h"
#include "converter/verify/ped_verifier.h"
#include "converter/verify/plant_verifier.h"
#include "converter/verify/ui_verifier.h"
#include "converter/verify/vehicle_verifier.h"

#include <cstdio>

namespace {

// Every asset category the command verifies, each run when the options
// select any of its assets.
struct AssetType {
    bool (*selects)(const convert::AssetOptions& options);
    int (*verify)(const convert::AssetOptions& options);
};

const AssetType kAssetTypes[] = {
    {convert::SelectsAnimations, verify::VerifyAnimationAssets},
    {convert::SelectsPeds, verify::VerifyPedAssets},
    {convert::SelectsVehicles, verify::VerifyVehicleAssets},
    {convert::SelectsObjects, convert::VerifyObjectAssets},
    {convert::SelectsTextureSets, verify::VerifyTextureSetAssets},
    {convert::SelectsClothes, verify::VerifyClothesAssets},
    {convert::SelectsPlants, verify::VerifyPlantAssets},
    {convert::SelectsCutscenes, verify::VerifyCutsceneAssets},
};

}

int RunVerify(const std::vector<std::wstring>& args) {
    convert::AssetOptions options;
    std::string error;
    if (!convert::ParseAssetOptions(args, false, true, options, error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const AssetType& type : kAssetTypes) {
        failures += type.selects(options) ? type.verify(options) : 0;
    }
    return failures == 0 ? 0 : 1;
}
