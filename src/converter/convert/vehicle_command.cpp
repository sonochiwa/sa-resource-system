#include "converter/convert/vehicle_command.h"

#include "converter/convert/vehicle_converter.h"
#include "converter/convert/vehicle_definition.h"
#include "converter/file_io.h"
#include "converter/librw_session.h"
#include "converter/verify/vehicle_verifier.h"

#include <cstdio>

namespace convert {

bool SelectVehicles(const GameFiles& files, const AssetOptions& options,
                    std::vector<std::string>& models, std::string& error) {
    if (options.assetsGiven && !options.allVehicles) {
        models = options.vehicles;
        return true;
    }
    return ListVehicleModels(files, models, error);
}

int ConvertVehicleAssets(const AssetOptions& options) {
    GameFiles files;
    LibrwSession session;
    TextureDictionary shared;
    std::vector<std::string> models;
    std::string error;
    if (!files.Open(options.gameDir, error) || !SelectVehicles(files, options, models, error) ||
        !session.Start(error) || !LoadSharedVehicleTextures(files, session, shared, error) ||
        !WriteSharedVehicleTextures(shared, options.outDir, error)) {
        // The librw session redirects stderr to capture its messages.
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const std::string& vehicle : models) {
        VehicleConversion result;
        error.clear();
        if (!ConvertVehicle(files, session, shared, vehicle, options.outDir, result, error)) {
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
    std::printf("%zu vehicle(s), %d failed\n", models.size(), failures);
    return failures;
}

}
