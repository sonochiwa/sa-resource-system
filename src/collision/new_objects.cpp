#include "collision/new_objects.h"

#include "collision/col_entry.h"
#include "collision/collision_cache.h"
#include "collision/glb_collision.h"
#include "cook/cook_store.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "model/gltf_document.h"
#include "registry/content_scan.h"
#include "vfs/data_binding.h"
#include "vfs/logical_path.h"
#include "vfs/virtual_image.h"

#include <windows.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace collision {
namespace {

using GameFunction = void(__cdecl*)();

// Slot names: the prefix and a number from 1. ColDef keeps 17 characters,
// and names that start like an interior archive make an interior slot.
constexpr char kSlotPrefix[] = "rs_new_objects_";

GameFunction g_loadAllBoundingBoxes = nullptr;

struct Group {
    std::string folder;
    std::vector<const registry::Asset*> members;
};

// Served new world objects whose model has no collision model after every
// archive loaded, by asset folder.
std::vector<Group> NewObjects(const registry::Content& content) {
    std::map<std::string, Group> groups;
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (!asset.newId || !IsWorldObject(asset.type) || !registry::IsServed(asset.type) ||
            asset.glbPath.empty()) {
            continue;
        }
        void* modelInfo = game::ModelInfo(asset.Id());
        if (!modelInfo || game::ModelColModel(modelInfo)) {
            continue;
        }
        const std::string folder(vfs::ParentPath(asset.key));
        Group& group = groups[folder];
        group.folder = folder;
        group.members.push_back(&asset);
    }
    std::vector<Group> list;
    for (auto& [folder, group] : groups) {
        list.push_back(std::move(group));
    }
    return list;
}

size_t FreeColSlots() {
    const auto* pool = *reinterpret_cast<const uint8_t* const*>(game::kColPool);
    if (!pool) {
        return 0;
    }
    const auto* byteMap = *reinterpret_cast<const uint8_t* const*>(pool + game::kPoolByteMap);
    const auto size = *reinterpret_cast<const int32_t*>(pool + game::kPoolSize);
    size_t free = 0;
    for (int32_t i = 0; i < size; ++i) {
        free += (byteMap[i] & game::kPoolFreeBit) != 0 ? 1 : 0;
    }
    return free;
}

// COL3 entries under each model's name and ID; a glb whose collision cannot
// be read gives its model an empty collision model.
std::vector<uint8_t> Compile(const Group& group, const std::string& slot) {
    std::vector<uint8_t> file;
    for (const registry::Asset* asset : group.members) {
        model::GltfDocument document;
        Model model;
        std::string error;
        if (!document.Load(asset->glbPath, error) || !ReadGlbCollision(document, model, error)) {
            core::Log("collision %s: %s: %s; the object gets an empty collision model",
                      slot.c_str(), asset->path.c_str(), error.c_str());
            model = Model();
        }
        const std::vector<uint8_t> entry =
            WriteCol3(asset->modelName, static_cast<uint16_t>(asset->Id()), model);
        file.insert(file.end(), entry.begin(), entry.end());
    }
    return file;
}

// The archive of a group from the cook store, compiled and written now
// when the store lacks it.
bool ArchiveOf(const registry::Content& content, const Group& group, const std::string& slot,
               cook::CookedFile& file) {
    cook::Stamp stamp("new object collision");
    for (const registry::Asset* asset : group.members) {
        stamp.Add(asset->key).Add(static_cast<uint64_t>(asset->Id()))
            .Add(AssetCollisionStamp(content, *asset));
    }
    const std::string name = "collision/new/" + slot;
    if (cook::Find(name, stamp.Value(), file)) {
        return true;
    }
    if (!cook::SaveNow(name, stamp.Value(), Compile(group, slot), file)) {
        core::Log("collision %s: the archive cannot be written", slot.c_str());
        return false;
    }
    return true;
}

// Loads the slot the way CColStore::LoadAllCollision loads the game's own:
// the first load binds each entry's model and records the slot's model range.
void LoadSlot(const registry::Content& content, const Group& group, const std::string& slot) {
    cook::CookedFile file;
    if (!ArchiveOf(content, group, slot, file)) {
        return;
    }
    const uint32_t buffer = *reinterpret_cast<const uint32_t*>(game::kStreamingBufferSize);
    if ((file.size + game::kSectorSize - 1) / game::kSectorSize > buffer) {
        core::Log("collision %s: %llu bytes do not fit the streaming buffer; %u new objects of "
                  "%s have no collision",
                  slot.c_str(), file.size, static_cast<unsigned>(group.members.size()),
                  group.folder.c_str());
        return;
    }
    const int32_t index = vfs::AddCollisionSlot(slot.c_str());
    const int32_t id = game::kColBase + index;
    if (index < 0 || vfs::BindFile(id, file.path, file.size) == 0) {
        core::Log("collision %s: no COL slot could be bound", slot.c_str());
        return;
    }
    game::RequestModel(id, 0);
    game::LoadAllRequestedModels(false);
    game::RemoveModel(id);
    core::Log("collision %s (slot %d): %u new objects of %s", slot.c_str(), index,
              static_cast<unsigned>(group.members.size()), group.folder.c_str());
}

void __cdecl LoadAllBoundingBoxesHook() {
    g_loadAllBoundingBoxes();
    const registry::Content* content = registry::ActiveContent();
    if (!content) {
        return;
    }
    std::vector<Group> groups = NewObjects(*content);
    if (groups.empty()) {
        return;
    }
    const size_t free = FreeColSlots();
    if (free == 0) {
        core::Log("collision: no free COL slot; the new world objects have no collision");
        return;
    }
    // More folders than free slots share the last one.
    while (groups.size() > free) {
        Group& last = groups[groups.size() - 2];
        for (const registry::Asset* asset : groups.back().members) {
            last.members.push_back(asset);
        }
        last.folder += ", " + groups.back().folder;
        groups.pop_back();
    }
    const DWORD start = GetTickCount();
    for (size_t i = 0; i < groups.size(); ++i) {
        LoadSlot(*content, groups[i], kSlotPrefix + std::to_string(i + 1));
    }
    core::Log("collision: new world objects in %u slots, %lu ms",
              static_cast<unsigned>(groups.size()), GetTickCount() - start);
}

}  // namespace

bool CreateNewObjectHook() {
    if (!core::CreatePatternHook(game::kLoadAllBoundingBoxes,
                                 reinterpret_cast<void*>(&LoadAllBoundingBoxesHook),
                                 reinterpret_cast<void**>(&g_loadAllBoundingBoxes))) {
        core::Log("collision: new world objects get no collision");
        return false;
    }
    return true;
}

}  // namespace collision
