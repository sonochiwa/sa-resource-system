#include "vfs/content_index.h"

#include "registry/content_scan.h"

#include <map>
#include <mutex>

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

const std::wstring& ContentRoot() {
    Publish();
    return g_contentRoot;
}

}  // namespace vfs
