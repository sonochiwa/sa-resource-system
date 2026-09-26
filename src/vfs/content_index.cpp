#include "vfs/content_index.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "vfs/manifest.h"

namespace vfs {
namespace {

constexpr size_t kMaxModelNameLength = 23;

std::vector<VehicleAsset> g_vehicles;
std::wstring g_contentRoot;

// The manifest's model file, default <asset name>.glb (format.md 2.2).
std::wstring FindGlb(const std::wstring& directory, const std::wstring& assetName,
                     const std::string& model) {
    const std::wstring file = model.empty() ? assetName + L".glb"
                                            : std::wstring(model.begin(), model.end());
    const std::wstring path = directory + L"\\" + file;
    return file.find_first_of(L"\\/") == std::wstring::npos && core::FileExists(path)
               ? path
               : std::wstring();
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
    asset.colors = manifest.colors;
    asset.glbPath = FindGlb(directory, name, manifest.model);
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
    g_contentRoot = gameDirectory + L"\\content";
    const std::wstring root = g_contentRoot + L"\\base\\vehicles";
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

const std::wstring& ContentRoot() {
    return g_contentRoot;
}

}  // namespace vfs
