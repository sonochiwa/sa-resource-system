#include "vfs/content_index.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "vfs/manifest.h"

namespace vfs {
namespace {

constexpr size_t kMaxModelNameLength = 23;

std::vector<VehicleAsset> g_vehicles;

// The glb is <model>.glb; a directory with a single differently named glb is
// accepted too, since the manifest does not name the file.
std::wstring FindGlb(const std::wstring& directory, const std::wstring& modelName) {
    const std::wstring expected = directory + L"\\" + modelName + L".glb";
    if (core::FileExists(expected)) {
        return expected;
    }
    const std::vector<std::wstring> glbs = core::ListFiles(directory, L"*.glb");
    if (glbs.size() == 1) {
        return directory + L"\\" + glbs.front();
    }
    return {};
}

void AddVehicle(const std::wstring& root, const std::wstring& name) {
    const std::wstring directory = root + L"\\" + name;
    const std::wstring manifestPath = directory + L"\\asset.json";
    if (!core::FileExists(manifestPath)) {
        return;
    }

    Manifest manifest;
    if (!ReadManifest(manifestPath, manifest)) {
        return;
    }
    const std::string modelName = core::Narrow(name);
    if (manifest.type != "vehicle" || manifest.legacyId < 0) {
        core::Log("vehicles/%s: not a vehicle with a legacyId, skipped", modelName.c_str());
        return;
    }
    if (modelName.size() > kMaxModelNameLength) {
        core::Log("vehicles/%s: model name longer than 23 characters", modelName.c_str());
        return;
    }
    if (FindVehicle(manifest.legacyId)) {
        core::Log("vehicles/%s: legacyId %d is already taken", modelName.c_str(),
                  manifest.legacyId);
        return;
    }

    VehicleAsset asset;
    asset.legacyId = manifest.legacyId;
    asset.modelName = modelName;
    asset.vehicleType = manifest.vehicleType;
    asset.directory = directory;
    asset.glbPath = FindGlb(directory, name);
    if (asset.glbPath.empty()) {
        core::Log("vehicles/%s: no glb", modelName.c_str());
        return;
    }
    core::Log("vehicles/%s: legacyId %d, %s", modelName.c_str(), asset.legacyId,
              core::Narrow(asset.glbPath).c_str());
    g_vehicles.push_back(std::move(asset));
}

}  // namespace

void ScanBaseContent(const std::wstring& gameDirectory) {
    const std::wstring root = gameDirectory + L"\\content\\base\\vehicles";
    for (const std::wstring& name : core::ListSubdirectories(root)) {
        AddVehicle(root, name);
    }
    core::Log("content\\base: %u vehicle assets", static_cast<unsigned>(g_vehicles.size()));
}

const VehicleAsset* FindVehicle(int32_t legacyId) {
    for (const VehicleAsset& asset : g_vehicles) {
        if (asset.legacyId == legacyId) {
            return &asset;
        }
    }
    return nullptr;
}

const std::vector<VehicleAsset>& Vehicles() {
    return g_vehicles;
}

}  // namespace vfs
