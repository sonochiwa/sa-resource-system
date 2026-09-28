#include "vfs/content_index.h"

#include "core/log.h"
#include "registry/content_scan.h"

#include <map>
#include <mutex>
#include <string>

namespace vfs {
namespace {

std::once_flag g_once;
std::vector<VehicleAsset> g_vehicles;
std::map<int32_t, size_t> g_byId;
std::vector<PedAsset> g_peds;
std::map<int32_t, size_t> g_pedById;
std::wstring g_contentRoot;

// Builds the lists once LoadLevel has activated the content; the vehicle and
// ped loaders only run after that. Peds loaded by name have no ID and stay out.
void Publish() {
    const registry::Content* content = registry::ActiveContent();
    if (!content) {
        return;
    }
    std::call_once(g_once, [content] {
        g_contentRoot = content->gameDirectory;
        for (const registry::Asset& asset : content->assets.Assets()) {
            if (asset.type == registry::AssetType::kPed && !asset.ids.empty()) {
                g_pedById[asset.Id()] = g_peds.size();
                g_peds.push_back({asset.Id(), asset.modelName, asset.directory, asset.glbPath});
            }
            if (asset.type != registry::AssetType::kVehicle || asset.ids.empty()) {
                continue;
            }
            g_byId[asset.Id()] = g_vehicles.size();
            g_vehicles.push_back({asset.Id(), asset.modelName, asset.vehicleType,
                                  asset.directory, asset.glbPath, asset.colors});
        }
    });
}

}  // namespace

const VehicleAsset* FindVehicle(int32_t legacyId) {
    Publish();
    auto found = g_byId.find(legacyId);
    return found != g_byId.end() ? &g_vehicles[found->second] : nullptr;
}

const std::vector<VehicleAsset>& Vehicles() {
    Publish();
    return g_vehicles;
}

const PedAsset* FindPed(int32_t legacyId) {
    Publish();
    auto found = g_pedById.find(legacyId);
    return found != g_pedById.end() ? &g_peds[found->second] : nullptr;
}

const std::vector<PedAsset>& Peds() {
    Publish();
    return g_peds;
}

bool UseLowerLayer(int32_t modelId) {
    Publish();
    const registry::Asset* before = registry::ServedAsset(modelId);
    if (!before) {
        return false;
    }
    const std::string failed = before->layerName;
    const registry::Asset* asset = registry::UseLowerSource(modelId);
    if (!asset) {
        return false;
    }
    core::Log("vfs: %s: the glb of layer %s cannot be built; using the copy of layer %s",
              asset->path.c_str(), failed.c_str(), asset->layerName.c_str());
    if (auto found = g_byId.find(modelId); found != g_byId.end()) {
        g_vehicles[found->second].directory = asset->directory;
        g_vehicles[found->second].glbPath = asset->glbPath;
    }
    if (auto found = g_pedById.find(modelId); found != g_pedById.end()) {
        g_peds[found->second].directory = asset->directory;
        g_peds[found->second].glbPath = asset->glbPath;
    }
    return true;
}

const std::wstring& ContentRoot() {
    Publish();
    return g_contentRoot;
}

}  // namespace vfs
