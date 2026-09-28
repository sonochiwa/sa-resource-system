#include "vfs/model_binding.h"

#include "cook/asset_stamps.h"
#include "cook/cook_store.h"
#include "core/log.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/object_api.h"
#include "vfs/logical_path.h"
#include "vfs/virtual_image.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace vfs {
namespace {

constexpr int32_t kModelCount = 20000;

size_t g_cookedFiles = 0;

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

// The store name and stamp of what a resource cooks to.
struct CookTarget {
    std::string name;
    uint64_t stamp = 0;
};

CookTarget AssetTarget(const registry::Content& content, const registry::Asset& asset,
                       const std::string& suffix, bool withTextures) {
    return {cook::AssetCookName(asset, suffix.c_str()),
            cook::AssetStamp(content, asset, suffix.c_str(), withTextures)};
}

// A dictionary of world objects holds the textures of every served model
// that uses it (object_txd.h), so its stamp covers all of them.
CookTarget SharedDictionaryTarget(const registry::Content& content,
                                  const registry::Asset& first,
                                  const std::vector<int32_t>& models) {
    cook::Stamp stamp("shared txd");
    for (const int32_t id : models) {
        if (const registry::Asset* member = registry::ServedAsset(id)) {
            stamp.Add(cook::AssetStamp(content, *member, "txd", true));
        }
    }
    const std::string owner =
        first.textureDictionary.empty() ? first.key : vfs::PathKey(first.textureDictionary);
    return {"txd/" + owner + ".txd", stamp.Value()};
}

bool UsesSharedDictionary(registry::AssetType type) {
    return type != registry::AssetType::kVehicle && type != registry::AssetType::kPed;
}

// Binds a resource to its cooked file when that is current, else to the glb
// (unless keepArchive), whose loader then cooks it.
bool BindCookable(int32_t streamingId, const registry::Asset& asset, const CookTarget& target,
                  bool keepArchive = false) {
    if (IsBound(streamingId)) {
        return false;
    }
    const std::string& name = target.name;
    const uint64_t stamp = target.stamp;
    cook::CookedFile cooked;
    const bool isCooked = cook::Find(name, stamp, cooked);
    if (!isCooked && keepArchive) {
        cook::SetTarget(streamingId, name, stamp);
        return false;
    }
    const bool bound = isCooked ? BindFile(streamingId, cooked.path, cooked.size) != 0
                                : BindFile(streamingId, asset.glbPath, asset.glbSize) != 0;
    if (bound) {
        cook::SetTarget(streamingId, name, stamp);
    }
    g_cookedFiles += bound && isCooked ? 1 : 0;
    return bound;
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
size_t BindPaintjobs(const registry::Content& content, const registry::Asset& asset,
                     void* modelInfo) {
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
        const std::string suffix = "pj" + std::to_string(k + 1);
        bound += BindCookable(game::kTxdBase + slots[k], asset,
                              AssetTarget(content, asset, suffix, true)) ? 1 : 0;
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
            // Only vehicle and ped models cook; world objects and weapons read
            // their glb.
            const bool modelBound =
                UsesSharedDictionary(asset.type)
                    ? BindFile(id, asset.glbPath, asset.glbSize) != 0
                    : BindCookable(id, asset, AssetTarget(content, asset, "dff", false));
            counts.models += modelBound ? 1 : 0;
            if (asset.type == registry::AssetType::kVehicle && game::IsVehicleModel(modelInfo)) {
                counts.paintjobs += BindPaintjobs(content, asset, modelInfo);
            }
            const int16_t txd = game::ModelTxdIndex(modelInfo);
            auto found = users.find(txd);
            if (txd < 0 || found == users.end() || !decided.insert(txd).second) {
                continue;
            }
            const CookTarget dictionary =
                UsesSharedDictionary(asset.type)
                    ? SharedDictionaryTarget(content, asset, found->second)
                    : AssetTarget(content, asset, "txd", true);
            if (!AllServed(found->second) || !ChildrenServed(txd, users)) {
                ++counts.sharedDictionaries;
                core::Log("vfs: %s: its texture dictionary is shared with %u models, or has "
                          "child dictionaries, of types without a loader; it stays in the IMG "
                          "archives",
                          asset.path.c_str(), static_cast<unsigned>(found->second.size()));
                // The loader builds it from the glb all the same; once cooked it
                // streams from the cooked file.
                BindCookable(game::kTxdBase + txd, asset, dictionary, true);
                continue;
            }
            counts.dictionaries += BindCookable(game::kTxdBase + txd, asset, dictionary) ? 1 : 0;
        }
    }
    counts.cooked = g_cookedFiles;
    return counts;
}

}  // namespace vfs
