#include "vfs/content_index.h"

#include "registry/content_scan.h"

#include <map>
#include <mutex>

namespace vfs {
namespace {

std::once_flag g_once;
std::vector<VehicleAsset> g_vehicles;
std::map<int32_t, size_t> g_byId;
std::wstring g_contentRoot;

// Builds the list once the scan has finished; the vehicle loader only runs
// after LoadLevel waited for it.
void Publish() {
    const registry::Content* content = registry::ReadyContent();
    if (!content) {
        return;
    }
    std::call_once(g_once, [content] {
        g_contentRoot = content->gameDirectory;
        for (const registry::Asset& asset : content->assets.Assets()) {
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

const std::wstring& ContentRoot() {
    Publish();
    return g_contentRoot;
}

}  // namespace vfs
