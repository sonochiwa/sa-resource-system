#include "limits/vehicle_tables.h"

#include "core/code_patch.h"
#include "core/log.h"
#include "game/limit_addresses.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace limits {
namespace {

// The last model ID of the vanilla audio table (400 + 232 - 1).
constexpr int32_t kLastAudioModel = game::kVehicleAudioFirstModel +
                                    game::kVehicleAudioEntryCount - 1;
// The last vehicle ID the two stock checks accept.
constexpr int32_t kLastCheckedModel = 630;

std::vector<uint8_t> g_audioSettings;

const uint8_t* VanillaEntry(int32_t modelId) {
    return reinterpret_cast<const uint8_t*>(game::kVehicleAudioSettings) +
           (modelId - game::kVehicleAudioFirstModel) * game::kVehicleAudioEntrySize;
}

void MoveAudioTable(const registry::Content& content, int32_t lastModel) {
    const size_t entries = static_cast<size_t>(lastModel - game::kVehicleAudioFirstModel + 1);
    g_audioSettings.assign(entries * game::kVehicleAudioEntrySize, 0);
    for (size_t i = 0; i < entries; ++i) {
        const int32_t model = game::kVehicleAudioFirstModel + static_cast<int32_t>(i);
        const int32_t source = model <= kLastAudioModel ? model : game::kVehicleAudioSilentModel;
        std::memcpy(&g_audioSettings[i * game::kVehicleAudioEntrySize], VanillaEntry(source),
                    game::kVehicleAudioEntrySize);
    }
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (asset.type != registry::AssetType::kVehicle || !asset.newId || asset.ids.empty()) {
            continue;
        }
        // The vanilla vehicle at the end of the basedOn chain, as for the
        // other parent behaviour (vehicle/parent_behaviour.h).
        const int32_t parent = content.assets.VanillaVehicleParent(asset);
        const size_t index = static_cast<size_t>(asset.Id() - game::kVehicleAudioFirstModel);
        if (parent >= 0) {
            std::memcpy(&g_audioSettings[index * game::kVehicleAudioEntrySize],
                        VanillaEntry(parent), game::kVehicleAudioEntrySize);
            core::Log("limits: %s: vehicle audio of model %d", asset.path.c_str(), parent);
        } else {
            core::Log("limits: %s: vehicle audio silent (basedOn leads to no vanilla vehicle)",
                      asset.path.c_str());
        }
    }
    const auto base = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(g_audioSettings.data()));
    for (const core::CodeSite& site : game::kVehicleAudioReaders) {
        if (!core::PatchCode(site, game::kVehicleAudioDisplacement, &base, sizeof(base))) {
            core::Log("limits: vehicle audio table not moved; vehicles above ID %d read past it",
                      kLastAudioModel);
        }
    }
}

void RaiseModelChecks() {
    const uint32_t last = game::kLastModelId;
    core::PatchCode(game::kCarGeneratorModelCheck, game::kCarGeneratorCheckImmediate, &last,
                    sizeof(last));
    core::PatchCode(game::kRemapTxdModelRange, game::kRemapRangeImmediate, &last, sizeof(last));
}

}  // namespace

void ExtendVehicleTables(const registry::Content& content) {
    int32_t lastModel = 0;
    bool anyNew = false;
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (asset.type == registry::AssetType::kVehicle && asset.newId && !asset.ids.empty()) {
            anyNew = true;
            lastModel = std::max(lastModel, asset.Id());
        }
    }
    if (!anyNew) {
        return;
    }
    MoveAudioTable(content, std::max(lastModel, kLastAudioModel));
    if (lastModel > kLastCheckedModel) {
        RaiseModelChecks();
    }
}

}  // namespace limits
