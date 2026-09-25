#include "converter/convert/asset_options.h"

#include "converter/ascii_text.h"
#include "converter/convert/vehicle_definition.h"
#include "converter/file_io.h"

namespace convert {

namespace {

constexpr const char* kVehiclePrefix = "vehicles/";

bool AddAsset(const std::string& path, AssetOptions& options, std::string& error) {
    const std::string prefix = kVehiclePrefix;
    if (path.compare(0, prefix.size(), prefix) != 0 || path.size() == prefix.size() ||
        path.find('/', prefix.size()) != std::string::npos) {
        error = "unsupported asset path '" + path + "'; this build converts vehicles/<name>";
        return false;
    }
    options.vehicles.push_back(ToLowerAscii(path.substr(prefix.size())));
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
    if (!options.glbOverride.empty() && options.vehicles.size() != 1) {
        error = "--glb needs exactly one --asset";
        return false;
    }
    return true;
}

bool ResolveVehicleList(const GameFiles& files, AssetOptions& options, std::string& error) {
    return !options.vehicles.empty() || ListVehicleModels(files, options.vehicles, error);
}

}
