#include "streaming/streaming_hooks.h"

#include "clothes/clothes_loader.h"
#include "core/hook.h"
#include "core/log.h"
#include "cutscene/named_models.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/rw_api.h"
#include "game/rw_types.h"
#include "object/object_loader.h"
#include "object/object_txd.h"
#include "ped/ped_loader.h"
#include "registry/content_scan.h"
#include "ui/dictionary_hooks.h"
#include "vehicle/vehicle_loader.h"
#include "vfs/content_index.h"
#include "vfs/virtual_image.h"

#include <functional>
#include <iterator>
#include <set>
#include <vector>

namespace streaming {
namespace {

using LoadClumpFileFn = bool(__cdecl*)(game::RwStream*, uint32_t);
using LoadTxdFn = bool(__cdecl*)(int32_t, game::RwStream*);

LoadClumpFileFn g_loadClumpFile = nullptr;
LoadTxdFn g_loadTxd = nullptr;
LoadTxdFn g_startLoadTxd = nullptr;
LoadTxdFn g_finishLoadTxd = nullptr;

// Slots whose dictionary was loaded in StartLoadTxd; the streaming code still
// calls FinishLoadTxd for them with the second half of the TXD file.
std::set<int32_t> g_awaitingFinish;

// Runs the game's own CTxdStore::LoadTxd over the TXD file built from the
// clothes, vehicle or ped asset, the object assets of the slot, or the
// texture folder of a streamed model-less dictionary, so the dictionary and
// its parent link are set up as for a TXD from the IMG archives.
bool BuildDictionary(int32_t index) {
    std::vector<uint8_t> file = clothes::BuildTxd(index);
    if (file.empty()) {
        file = vehicle::BuildTxd(index);
    }
    if (file.empty()) {
        file = ped::BuildTxd(index);
    }
    if (file.empty()) {
        file = cutscene::BuildNamedTxd(index);
    }
    if (file.empty()) {
        file = ui::BuildStreamedDictionary(index);
    }
    if (file.empty()) {
        file = object::BuildObjectTxd(index);
    }
    if (file.empty()) {
        return false;
    }
    const bool loaded = vfs::LoadFromMemory(file, [index](game::RwStream* stream) {
        return g_loadTxd(index, stream);
    });
    if (!loaded) {
        core::Log("TXD %d: the built dictionary does not load", index);
    }
    return loaded;
}

// The one served model whose own or paintjob dictionary a slot is; -1 when
// none or several models use it (shared object dictionaries).
int32_t DictionaryOwner(int32_t index) {
    int32_t owner = -1;
    // Model IDs end where the dictionary IDs of the streaming table begin.
    for (int32_t id = 0; id < game::kTxdBase; ++id) {
        void* modelInfo = game::ModelInfo(id);
        if (!modelInfo) {
            continue;
        }
        bool uses = game::ModelTxdIndex(modelInfo) == index;
        if (game::IsVehicleModel(modelInfo)) {
            for (size_t i = 0; i < game::kVehicleRemapCount; ++i) {
                uses = uses || game::RemapTxdSlot(modelInfo, i) == index;
            }
        }
        if (uses && (owner >= 0 || !registry::ServedAsset(id))) {
            return -1;
        }
        owner = uses ? id : owner;
    }
    return owner;
}

// A dictionary built from content: the selected layer's glb, then the lower
// layers' copies of the owning asset (format.md 2.3).
bool InstallDictionary(int32_t index) {
    if (BuildDictionary(index)) {
        return true;
    }
    const int32_t owner = vfs::IsBound(game::kTxdBase + index) ? DictionaryOwner(index) : -1;
    while (owner >= 0 && vfs::UseLowerLayer(owner)) {
        if (BuildDictionary(index)) {
            return true;
        }
    }
    return false;
}

bool LoadServedClump(game::RwStream* stream, int32_t id) {
    return vehicle::LoadClump(stream, id) || ped::LoadClump(stream, id) ||
           cutscene::LoadNamedClump(stream, id) ||
           clothes::LoadClump(stream, id, g_loadClumpFile) || object::LoadClumpModel(id);
}

// A glb that cannot be built falls back to the lower layers' copies, then to
// the model's IMG archive entry (format.md 2.3).
bool __cdecl LoadClumpFileHook(game::RwStream* stream, uint32_t modelId) {
    const auto id = static_cast<int32_t>(modelId);
    if (LoadServedClump(stream, id)) {
        return true;
    }
    if (!vfs::IsBound(id)) {
        return g_loadClumpFile(stream, modelId);
    }
    while (vfs::UseLowerLayer(id)) {
        if (LoadServedClump(stream, id)) {
            return true;
        }
    }
    return vfs::LoadArchiveEntry(id, [modelId](game::RwStream* archive) {
        return g_loadClumpFile(archive, modelId);
    });
}

// A bound dictionary no content copy builds: its IMG archive entry, whole.
bool LoadArchiveTxd(int32_t index) {
    return vfs::LoadArchiveEntry(game::kTxdBase + index, [index](game::RwStream* archive) {
        return g_loadTxd(index, archive);
    });
}

bool __cdecl LoadTxdHook(int32_t index, game::RwStream* stream) {
    if (InstallDictionary(index)) {
        return true;
    }
    return vfs::IsBound(game::kTxdBase + index) ? LoadArchiveTxd(index)
                                                : g_loadTxd(index, stream);
}

bool __cdecl StartLoadTxdHook(int32_t index, game::RwStream* stream) {
    if (!InstallDictionary(index)) {
        if (!vfs::IsBound(game::kTxdBase + index)) {
            return g_startLoadTxd(index, stream);
        }
        if (!LoadArchiveTxd(index)) {
            return false;
        }
    }
    g_awaitingFinish.insert(index);
    return true;
}

bool __cdecl FinishLoadTxdHook(int32_t index, game::RwStream* stream) {
    return g_awaitingFinish.erase(index) != 0 || g_finishLoadTxd(index, stream);
}

struct HookEntry {
    const core::CodeSite& site;
    void* detour;
    void** original;
};

}  // namespace

bool CreateStreamingHooks() {
    const HookEntry hooks[] = {
        {game::kLoadClumpFile, reinterpret_cast<void*>(&LoadClumpFileHook),
         reinterpret_cast<void**>(&g_loadClumpFile)},
        {game::kLoadTxd, reinterpret_cast<void*>(&LoadTxdHook),
         reinterpret_cast<void**>(&g_loadTxd)},
        {game::kStartLoadTxd, reinterpret_cast<void*>(&StartLoadTxdHook),
         reinterpret_cast<void**>(&g_startLoadTxd)},
        {game::kFinishLoadTxd, reinterpret_cast<void*>(&FinishLoadTxdHook),
         reinterpret_cast<void**>(&g_finishLoadTxd)},
    };
    size_t created = 0;
    for (; created < std::size(hooks); ++created) {
        const HookEntry& hook = hooks[created];
        if (!core::CreateHook(hook.site, hook.detour, hook.original)) {
            break;
        }
    }
    if (created == std::size(hooks)) {
        return true;
    }
    for (size_t i = 0; i < created; ++i) {
        core::RemoveHook(hooks[i].site);
    }
    core::Log("streaming hooks not installed");
    return false;
}

}  // namespace streaming
