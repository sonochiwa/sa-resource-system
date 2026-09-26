#include "vfs/content_index.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "vfs/manifest.h"

namespace vfs {
namespace {

constexpr size_t kMaxModelNameLength = 23;

std::vector<VehicleAsset> g_vehicles;
std::vector<PedAsset> g_peds;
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

// Reads <root>\<name>\asset.json and checks what every asset with a legacy ID
// needs: the type, a free ID, a model name the engine can hold and a glb.
bool ReadAsset(const std::wstring& root, const std::wstring& name, const char* category,
               const char* type, Manifest& manifest, std::wstring& glbPath) {
    const std::wstring directory = root + L"\\" + name;
    const std::wstring manifestPath = directory + L"\\asset.json";
    if (!core::FileExists(manifestPath) || !ReadManifest(manifestPath, manifest)) {
        return false;
    }
    const std::string modelName = core::Narrow(name);
    if (manifest.type != type || manifest.legacyId < 0) {
        core::Log("%s/%s: not a %s with a legacyId, skipped", category, modelName.c_str(), type);
        return false;
    }
    if (modelName.size() > kMaxModelNameLength) {
        core::Log("%s/%s: model name longer than 23 characters", category, modelName.c_str());
        return false;
    }
    if (FindVehicle(manifest.legacyId) || FindPed(manifest.legacyId)) {
        core::Log("%s/%s: legacyId %d is already taken", category, modelName.c_str(),
                  manifest.legacyId);
        return false;
    }
    glbPath = FindGlb(directory, name, manifest.model);
    if (glbPath.empty()) {
        core::Log("%s/%s: no glb", category, modelName.c_str());
        return false;
    }
    core::Log("%s/%s: legacyId %d, %s", category, modelName.c_str(), manifest.legacyId,
              core::Narrow(glbPath).c_str());
    return true;
}

void AddVehicle(const std::wstring& root, const std::wstring& name) {
    Manifest manifest;
    std::wstring glbPath;
    if (!ReadAsset(root, name, "vehicles", "vehicle", manifest, glbPath)) {
        return;
    }
    VehicleAsset asset;
    asset.legacyId = manifest.legacyId;
    asset.modelName = core::Narrow(name);
    asset.vehicleType = manifest.vehicleType;
    asset.directory = root + L"\\" + name;
    asset.colors = manifest.colors;
    asset.glbPath = glbPath;
    g_vehicles.push_back(std::move(asset));
}

void AddPed(const std::wstring& root, const std::wstring& name) {
    Manifest manifest;
    std::wstring glbPath;
    if (!ReadAsset(root, name, "peds", "ped", manifest, glbPath)) {
        return;
    }
    g_peds.push_back(PedAsset{manifest.legacyId, core::Narrow(name), root + L"\\" + name, glbPath});
}

}  // namespace

void ScanBaseContent(const std::wstring& gameDirectory) {
    g_contentRoot = gameDirectory + L"\\content";
    const std::wstring vehicles = g_contentRoot + L"\\base\\vehicles";
    for (const std::wstring& name : core::ListSubdirectories(vehicles)) {
        AddVehicle(vehicles, name);
    }
    const std::wstring peds = g_contentRoot + L"\\base\\peds";
    for (const std::wstring& name : core::ListSubdirectories(peds)) {
        AddPed(peds, name);
    }
    core::Log("content\\base: %u vehicle assets, %u ped assets",
              static_cast<unsigned>(g_vehicles.size()), static_cast<unsigned>(g_peds.size()));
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

const PedAsset* FindPed(int32_t legacyId) {
    for (const PedAsset& asset : g_peds) {
        if (asset.legacyId == legacyId) {
            return &asset;
        }
    }
    return nullptr;
}

const std::vector<PedAsset>& Peds() {
    return g_peds;
}

const std::wstring& ContentRoot() {
    return g_contentRoot;
}

}  // namespace vfs
