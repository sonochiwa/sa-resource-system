#include "converter/verify/verify_command.h"

#include "converter/convert/asset_options.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/verify/anim_verifier.h"
#include "converter/verify/vehicle_verifier.h"

#include <cstdio>

int RunVerify(const std::vector<std::wstring>& args) {
    convert::AssetOptions options;
    convert::GameFiles files;
    LibrwSession session;
    convert::TextureDictionary shared;
    std::string error;
    if (!convert::ParseAssetOptions(args, false, true, options, error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    const int animationFailures =
        convert::SelectsAnimations(options) ? verify::VerifyAnimationAssets(options) : 0;
    if (options.assetsGiven && options.vehicles.empty()) {
        return animationFailures == 0 ? 0 : 1;
    }
    if (!files.Open(options.gameDir, error) ||
        !convert::ResolveVehicleList(files, options, error) || !session.Start(error) ||
        !convert::LoadSharedVehicleTextures(files, session, shared, error)) {
        // The librw session redirects stderr to capture its messages.
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const std::string& vehicle : options.vehicles) {
        if (!verify::VerifyVehicle(files, session, shared, vehicle, options.outDir,
                                   options.glbOverride)) {
            ++failures;
        }
    }
    std::printf("%zu vehicle(s) verified, %d with differences\n", options.vehicles.size(),
                failures);
    return failures == 0 && animationFailures == 0 ? 0 : 1;
}
