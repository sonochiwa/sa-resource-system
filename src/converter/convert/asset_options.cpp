#include "converter/convert/asset_options.h"

#include "converter/ascii_text.h"
#include "converter/convert/vehicle_definition.h"
#include "converter/file_io.h"

namespace convert {

namespace {

constexpr const char* kVehicleCategory = "vehicles";
constexpr const char* kAnimationCategory = "anims";
constexpr const char* kPedCategory = "peds";

// For "<category>/<name>" sets name (lower case) and returns true.
bool AssetName(const std::string& path, const std::string& category, std::string& name) {
    const std::string prefix = category + "/";
    if (path.compare(0, prefix.size(), prefix) != 0 || path.size() == prefix.size() ||
        path.find('/', prefix.size()) != std::string::npos) {
        return false;
    }
    name = ToLowerAscii(path.substr(prefix.size()));
    return true;
}

bool AddAsset(const std::string& path, AssetOptions& options, std::string& error) {
    options.assetsGiven = true;
    std::string name;
    if (path == kAnimationCategory) {
        options.allAnimations = true;
    } else if (path == kPedCategory) {
        options.allPeds = true;
    } else if (AssetName(path, kAnimationCategory, name)) {
        options.animations.push_back(name);
    } else if (AssetName(path, kPedCategory, name)) {
        options.peds.push_back(name);
    } else if (AssetName(path, kVehicleCategory, name)) {
        options.vehicles.push_back(name);
    } else {
        error = "unsupported asset path '" + path +
                "'; this build converts vehicles/<name>, anims, anims/<name>, peds and "
                "peds/<name>";
        return false;
    }
    return true;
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
        } else if (option == L"--glb" && allowGlb && hasValue) {
            options.glbOverride = args[++i];
        } else if (option == L"--verify" && allowVerify) {
            options.verify = true;
        } else {
            error = "unknown or incomplete option '" + PathToUtf8(option) + "'";
            return false;
        }
    }
    const size_t named = options.vehicles.size() + options.animations.size() + options.peds.size();
    if (!options.glbOverride.empty() &&
        (named != 1 || options.allAnimations || options.allPeds)) {
        error = "--glb needs exactly one --asset";
        return false;
    }
    return true;
}

bool ResolveVehicleList(const GameFiles& files, AssetOptions& options, std::string& error) {
    return options.assetsGiven || ListVehicleModels(files, options.vehicles, error);
}

bool SelectsAnimations(const AssetOptions& options) {
    return !options.assetsGiven || options.allAnimations || !options.animations.empty();
}

bool SelectsPeds(const AssetOptions& options) {
    return !options.assetsGiven || options.allPeds || !options.peds.empty();
}

bool SelectsVehicles(const AssetOptions& options) {
    return !options.assetsGiven || !options.vehicles.empty();
}

}
