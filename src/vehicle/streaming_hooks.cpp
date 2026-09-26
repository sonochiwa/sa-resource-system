#include "vehicle/streaming_hooks.h"

#include "core/hook.h"
#include "core/log.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/rw_api.h"
#include "game/rw_types.h"
#include "object/object_loader.h"
#include "object/object_txd.h"
#include "vehicle/vehicle_loader.h"

#include <iterator>
#include <set>
#include <vector>

namespace vehicle {
namespace {

using LoadClumpFileFn = bool(__cdecl*)(game::RwStream*, uint32_t);
using LoadTxdFn = bool(__cdecl*)(int32_t, game::RwStream*);

LoadClumpFileFn g_loadClumpFile = nullptr;
LoadTxdFn g_loadTxd = nullptr;
LoadTxdFn g_startLoadTxd = nullptr;
LoadTxdFn g_finishLoadTxd = nullptr;

// Slots whose dictionary was built in StartLoadTxd; the streaming code still
// calls FinishLoadTxd for them with the second half of the TXD file.
std::set<int32_t> g_awaitingFinish;
// Slots whose object dictionary CTxdStore::LoadTxd read whole in StartLoadTxd,
// parent link included.
std::set<int32_t> g_objectAwaitingFinish;

bool InstallDictionary(int32_t index) {
    game::RwTexDictionary* dictionary = BuildTxd(index);
    if (!dictionary) {
        return false;
    }
    if (!game::SetTxdDictionary(index, dictionary)) {
        game::RwTexDictionaryDestroy(dictionary);
        return false;
    }
    return true;
}

// Runs the game's own CTxdStore::LoadTxd over the TXD file built from the
// object assets of the slot, so the dictionary and its parent link are set
// up as for a TXD from the IMG archives.
bool LoadObjectDictionary(int32_t index) {
    std::vector<uint8_t> file = object::BuildObjectTxd(index);
    if (file.empty()) {
        return false;
    }
    game::RwMemory memory = {file.data(), static_cast<uint32_t>(file.size())};
    game::RwStream* stream = game::RwStreamOpen(game::kStreamMemory, game::kStreamRead, &memory);
    if (!stream) {
        return false;
    }
    const bool loaded = g_loadTxd(index, stream);
    game::RwStreamClose(stream, &memory);
    if (!loaded) {
        core::Log("TXD %d: the object dictionary does not load; reading the archive", index);
    }
    return loaded;
}

bool __cdecl LoadClumpFileHook(game::RwStream* stream, uint32_t modelId) {
    if (LoadClump(stream, static_cast<int32_t>(modelId))) {
        return true;
    }
    if (object::LoadClumpModel(static_cast<int32_t>(modelId))) {
        return true;
    }
    return g_loadClumpFile(stream, modelId);
}

bool __cdecl LoadTxdHook(int32_t index, game::RwStream* stream) {
    if (InstallDictionary(index)) {
        game::SetupTxdParent(index);
        return true;
    }
    return LoadObjectDictionary(index) || g_loadTxd(index, stream);
}

bool __cdecl StartLoadTxdHook(int32_t index, game::RwStream* stream) {
    if (InstallDictionary(index)) {
        g_awaitingFinish.insert(index);
        return true;
    }
    if (LoadObjectDictionary(index)) {
        g_objectAwaitingFinish.insert(index);
        return true;
    }
    return g_startLoadTxd(index, stream);
}

bool __cdecl FinishLoadTxdHook(int32_t index, game::RwStream* stream) {
    if (g_objectAwaitingFinish.erase(index) != 0) {
        return true;
    }
    if (g_awaitingFinish.erase(index) != 0) {
        game::SetupTxdParent(index);
        return true;
    }
    return g_finishLoadTxd(index, stream);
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

}  // namespace vehicle
