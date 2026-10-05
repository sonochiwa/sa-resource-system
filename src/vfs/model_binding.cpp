#include "vfs/model_binding.h"

#include "core/log.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/object_api.h"
#include "native/asset_stamps.h"
#include "native/native_store.h"
#include "vfs/content_index.h"
#include "vfs/dictionary_owner.h"
#include "vfs/logical_path.h"
#include "vfs/virtual_image.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace vfs {
namespace {

constexpr int32_t kModelCount = 20000;

size_t g_nativeFiles = 0;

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

// The targets of a resource built from an asset: one per layer's copy, the
// current copy first.
std::vector<native::Target> AssetTargets(const registry::Content& content,
                                         const registry::Asset& asset, const std::string& suffix,
                                         bool withTextures) {
    return native::AssetTargets(content, asset, suffix.c_str(), withTextures);
}

// A dictionary of world objects holds the textures of every served model
// that uses it (object_txd.h), so its stamp covers all of them.
std::vector<native::Target> SharedDictionaryTarget(const registry::Content& content,
                                                   const registry::Asset& first,
                                                   const std::vector<int32_t>& models) {
    native::Stamp stamp("shared txd");
    for (const int32_t id : models) {
        if (const registry::Asset* member = registry::ServedAsset(id)) {
            stamp.Add(native::AssetStamp(content, *member, "txd", true));
        }
    }
    const std::string owner =
        first.textureDictionary.empty() ? first.key : vfs::PathKey(first.textureDictionary);
    return {{"txd/" + owner + ".txd", stamp.Value()}};
}

// A vehicle's or ped's own dictionary also holds the textures of the objects
// that name it (object_txd.h), so the stamp of each copy covers them too.
std::vector<native::Target> OwnedDictionaryTargets(const registry::Content& content,
                                                   const registry::Asset& asset,
                                                   const std::vector<DictionaryUser>& users) {
    std::vector<native::Target> targets = AssetTargets(content, asset, "txd", true);
    std::vector<uint64_t> members;
    for (const DictionaryUser& user : users) {
        const registry::Asset* member = registry::ServedAsset(user.modelId);
        if (member && !OwnsDictionary(user.type)) {
            members.push_back(native::AssetStamp(content, *member, "txd", true));
        }
    }
    for (native::Target& target : targets) {
        if (!members.empty()) {
            native::Stamp stamp("owned txd");
            stamp.Add(target.stamp);
            for (const uint64_t member : members) {
                stamp.Add(member);
            }
            target.stamp = stamp.Value();
        }
    }
    return targets;
}

bool UsesSharedDictionary(registry::AssetType type) {
    return !OwnsDictionary(type);
}

// The served models of every dictionary slot, in asset order, as the binding
// loop meets them.
std::map<int32_t, std::vector<DictionaryUser>> ServedUsers(const registry::Content& content) {
    std::map<int32_t, std::vector<DictionaryUser>> users;
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (!registry::IsServed(asset.type) || asset.glbPath.empty()) {
            continue;
        }
        for (int32_t id : asset.ids) {
            void* modelInfo = game::ModelInfo(id);
            const int16_t txd = modelInfo ? game::ModelTxdIndex(modelInfo) : -1;
            if (txd >= 0) {
                users[txd].push_back({id, asset.type});
            }
        }
    }
    return users;
}

// A model whose model or dictionary failed to build from its current copy in
// an earlier start begins at the next copy, down to the lowest (format.md
// 2.2), so its resources bind and build that copy. A shared dictionary has no
// copies of its own.
void SkipFailedCopies(const registry::Content& content, const registry::Asset& asset,
                      int32_t modelId) {
    if (asset.lower.empty()) {
        return;
    }
    const bool ownDictionary = !UsesSharedDictionary(asset.type);
    const std::vector<native::Target> models = AssetTargets(content, asset, "dff", false);
    const std::vector<native::Target> dictionaries =
        ownDictionary ? AssetTargets(content, asset, "txd", true) : std::vector<native::Target>();
    const auto failed = [&](size_t i) {
        return native::Failed(models[i]) || (ownDictionary && native::Failed(dictionaries[i]));
    };
    for (size_t i = 0; i + 1 < models.size() && failed(i); ++i) {
        UseLowerLayer(modelId);
    }
}

// Binds a resource to the native file of its current copy when that exists,
// else to the copy's glb (unless keepArchive), whose loader then writes the
// native file. owner is the model whose copies the resource follows, or -1.
bool BindNativeOrGlb(int32_t streamingId, const registry::Asset& asset,
                     std::vector<native::Target> copies, int32_t owner = -1) {
    if (IsBound(streamingId)) {
        return false;
    }
    native::StoredFile stored;
    const bool found = native::Find(copies.front().name, copies.front().stamp, stored);
    const bool bound = found ? BindFile(streamingId, stored.path, stored.size) != 0
                                : BindFile(streamingId, asset.glbPath, asset.glbSize) != 0;
    if (bound) {
        native::SetTargets(streamingId, std::move(copies), owner);
    }
    g_nativeFiles += bound && found ? 1 : 0;
    return bound;
}

// Models of a child dictionary look textures up in its parent by name, so a
// parent whose children's models lack content misses their textures.
bool ChildrenServed(int32_t txd, const std::map<int32_t, std::vector<int32_t>>& users) {
    for (const auto& [slot, models] : users) {
        if (game::TxdParentSlot(slot) == txd && !AllServed(models)) {
            return false;
        }
    }
    return true;
}

// The paintjob dictionaries of a vehicle: the slots AssignRemapTxd gave the
// names of maps/streaming.json, then new slots named <model><n> for further variants.
size_t BindPaintjobs(const registry::Content& content, const registry::Asset& asset,
                     int32_t modelId, void* modelInfo) {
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
        bound += BindNativeOrGlb(game::kTxdBase + slots[k], asset,
                                 AssetTargets(content, asset, suffix, true), modelId)
                     ? 1
                     : 0;
    }
    return bound;
}

}  // namespace

ModelBindingCounts BindServedModels(const registry::Content& content) {
    ModelBindingCounts counts;
    const std::map<int32_t, std::vector<int32_t>> users = DictionaryUsers();
    // World objects share dictionaries: each slot is bound once, by its owner.
    const std::map<int32_t, std::vector<DictionaryUser>> served = ServedUsers(content);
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
            SkipFailedCopies(content, asset, id);
            const bool modelBound =
                BindNativeOrGlb(id, asset, AssetTargets(content, asset, "dff", false), id);
            counts.models += modelBound ? 1 : 0;
            if (asset.type == registry::AssetType::kVehicle && game::IsVehicleModel(modelInfo)) {
                counts.paintjobs += BindPaintjobs(content, asset, id, modelInfo);
            }
            const int16_t txd = game::ModelTxdIndex(modelInfo);
            auto found = users.find(txd);
            auto slot = served.find(txd);
            if (txd < 0 || found == users.end() || slot == served.end() ||
                SlotOwner(slot->second)->modelId != id) {
                continue;
            }
            const std::vector<native::Target> dictionary =
                UsesSharedDictionary(asset.type)
                    ? SharedDictionaryTarget(content, asset, found->second)
                    : OwnedDictionaryTargets(content, asset, slot->second);
            const int32_t owner = UsesSharedDictionary(asset.type) ? -1 : id;
            if (!AllServed(found->second) || !ChildrenServed(txd, users)) {
                ++counts.sharedDictionaries;
                core::Log("vfs: %s: its texture dictionary is also named by models without "
                          "content (they are not loaded); it is built from the assets",
                          asset.path.c_str());
            }
            counts.dictionaries +=
                BindNativeOrGlb(game::kTxdBase + txd, asset, dictionary, owner) ? 1 : 0;
        }
    }
    counts.nativeFiles = g_nativeFiles;
    return counts;
}

}  // namespace vfs
