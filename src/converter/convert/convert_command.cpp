#include "converter/convert/convert_command.h"

#include "converter/convert/anim_command.h"
#include "converter/convert/asset_options.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/verify/vehicle_verifier.h"

#include <cstdio>

namespace {

int Fail(const std::string& message) {
    // The librw session redirects stderr to capture its messages, so errors go to stdout.
    std::printf("error: %s\n", message.c_str());
    return 1;
}

}

int RunConvert(const std::vector<std::wstring>& args) {
    convert::AssetOptions options;
    std::string error;
    if (!convert::ParseAssetOptions(args, true, false, options, error)) {
        return Fail(error);
    }
    const int animationFailures =
        convert::SelectsAnimations(options) ? convert::ConvertAnimationAssets(options) : 0;
    if (options.assetsGiven && options.vehicles.empty()) {
        return animationFailures == 0 ? 0 : 1;
    }
    convert::GameFiles files;
    LibrwSession session;
    convert::TextureDictionary shared;
    if (!files.Open(options.gameDir, error) ||
        !convert::ResolveVehicleList(files, options, error) || !session.Start(error) ||
        !convert::LoadSharedVehicleTextures(files, session, shared, error) ||
        !convert::WriteSharedVehicleTextures(shared, options.outDir, error)) {
        return Fail(error);
    }
    int failures = 0;
    for (const std::string& vehicle : options.vehicles) {
        convert::VehicleConversion result;
        error.clear();
        if (!convert::ConvertVehicle(files, session, shared, vehicle, options.outDir, result,
                                     error)) {
            std::printf("vehicles/%s: FAILED: %s\n", vehicle.c_str(), error.c_str());
            ++failures;
            continue;
        }
        std::printf("vehicles/%s: %s\n", vehicle.c_str(), PathToUtf8(result.glb).c_str());
        for (const std::string& note : result.notes) {
            std::printf("  note: %s\n", note.c_str());
        }
        if (options.verify &&
            !verify::VerifyVehicle(files, session, shared, vehicle, options.outDir, {})) {
            ++failures;
        }
    }
    std::printf("%zu vehicle(s), %d failed\n", options.vehicles.size(), failures);
    return failures == 0 && animationFailures == 0 ? 0 : 1;
}
