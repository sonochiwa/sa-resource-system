#include "vfs/model_binding.h"

#include "core/log.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/object_api.h"
#include "vfs/virtual_image.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace vfs {
namespace {

constexpr int32_t kModelCount = 20000;

using NameFunction = int32_t(__cdecl*)(const char*);

int32_t FindTxdSlot(const char* name) {
    return reinterpret_cast<NameFunction>(game::kFindTxdSlot.address)(name);
}

int32_t AddTxdSlot(const char* name) {
    return reinterpret_cast<NameFunction>(game::kAddTxdSlot.address)(name);
}

// Model IDs by texture dictionary slot, over every model info.
std::map<int32_t, std::vector<int32_t>> DictionaryUsers() {
    std::map<int32_t, std::vector<int32_t>> users;
    for (int32_t id = 0; id < kModelCount; ++id) {
        if (void* modelInfo = game::ModelInfo(id)) {
            const int16_t txd = game::ModelTxdIndex(modelInfo);
            if (txd >= 0) {
                users[txd].push_back(id);
            }
        }
    }
    return users;
}

bool AllServed(const std::vector<int32_t>& models) {
    for (int32_t id : models) {
        if (!registry::ServedAsset(id)) {
            return false;
        }
    }
    return true;
}

// Models of a child dictionary look textures up in its parent by name, so a
// parent is built from assets only when the models of its children are
// served too.
bool ChildrenServed(int32_t txd, const std::map<int32_t, std::vector<int32_t>>& users) {
    for (const auto& [slot, models] : users) {
        if (game::TxdParentSlot(slot) == txd && !AllServed(models)) {
            return false;
        }
    }
    return true;
}

// The paintjob dictionaries of a vehicle: the slots the IMG pass assigned in
// directory order, then new slots named <model><n> for further variants.
size_t BindPaintjobs(const registry::Asset& asset, void* modelInfo) {
    std::vector<int16_t> slots;
    for (size_t i = 0; i < game::kVehicleRemapCount; ++i) {
        const int16_t slot = game::RemapTxdSlot(modelInfo, i);
        if (slot >= 0) {
            slots.push_back(slot);
        }
    }
    size_t bound = 0;
    const size_t wanted = std::min<size_t>(static_cast<size_t>(asset.paintjobs),
                                           game::kVehicleRemapCount);
    for (size_t k = 0; k < wanted; ++k) {
        if (k >= slots.size()) {
            const std::string name = asset.modelName + std::to_string(k + 1);
            int32_t slot = FindTxdSlot(name.c_str());
            slot = slot >= 0 ? slot : AddTxdSlot(name.c_str());
            if (slot < 0) {
                break;
            }
            game::SetRemapTxdSlot(modelInfo, slots.size(), static_cast<int16_t>(slot));
            slots.push_back(static_cast<int16_t>(slot));
        }
        bound += BindFile(game::kTxdBase + slots[k], asset.glbPath, asset.glbSize) != 0 ? 1 : 0;
    }
    return bound;
}

}  // namespace

ModelBindingCounts BindServedModels(const registry::Content& content) {
    ModelBindingCounts counts;
    const std::map<int32_t, std::vector<int32_t>> users = DictionaryUsers();
    // Slots already bound or kept in the IMG archives: world objects share
    // dictionaries, and the first served user binds it.
    std::set<int32_t> decided;
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (!registry::IsServed(asset.type) || asset.glbPath.empty()) {
            continue;
        }
        for (int32_t id : asset.ids) {
            void* modelInfo = game::ModelInfo(id);
            if (!modelInfo) {
                core::Log("vfs: %s: model %d has no model info; not streamed", asset.path.c_str(),
                          id);
                continue;
            }
            counts.models += BindFile(id, asset.glbPath, asset.glbSize) != 0 ? 1 : 0;
            if (asset.type == registry::AssetType::kVehicle && game::IsVehicleModel(modelInfo)) {
                counts.paintjobs += BindPaintjobs(asset, modelInfo);
            }
            const int16_t txd = game::ModelTxdIndex(modelInfo);
            auto found = users.find(txd);
            if (txd < 0 || found == users.end() || !decided.insert(txd).second) {
                continue;
            }
            if (!AllServed(found->second) || !ChildrenServed(txd, users)) {
                ++counts.sharedDictionaries;
                core::Log("vfs: %s: its texture dictionary is shared with %u models, or has "
                          "child dictionaries, of types without a loader; it stays in the IMG "
                          "archives",
                          asset.path.c_str(), static_cast<unsigned>(found->second.size()));
                continue;
            }
            counts.dictionaries +=
                BindFile(game::kTxdBase + txd, asset.glbPath, asset.glbSize) != 0 ? 1 : 0;
        }
    }
    return counts;
}

}  // namespace vfs
