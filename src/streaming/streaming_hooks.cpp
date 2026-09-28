#include "streaming/streaming_hooks.h"

#include "anim/load_hook.h"
#include "clothes/clothes_loader.h"
#include "cook/background_cook.h"
#include "cook/cook_store.h"
#include "cook/cooked_file.h"
#include "core/hook.h"
#include "core/log.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/rw_api.h"
#include "game/rw_types.h"
#include "model/gltf_document.h"
#include "object/object_loader.h"
#include "object/object_txd.h"
#include "ped/ped_loader.h"
#include "streaming/convert_hook.h"
#include "ui/dictionary_hooks.h"
#include "vehicle/vehicle_loader.h"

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
bool g_backgroundCooking = true;

// The TXD file of a slot built from its asset (the streamed glb when the
// stream holds it), or from the texture folder of a streamed model-less
// dictionary; empty for other slots.
std::vector<uint8_t> BuildDictionary(int32_t index, game::RwStream* stream,
                                     std::vector<uint8_t>& check) {
    const uint8_t* data = nullptr;
    size_t size = 0;
    const model::GlbView glb = game::MemoryStreamBytes(stream, data, size)
                                   ? model::GlbInBuffer(data, size)
                                   : model::GlbView{};
    std::vector<uint8_t> file = clothes::BuildTxd(index);
    if (file.empty()) {
        file = vehicle::BuildTxd(index, glb, check);
    }
    if (file.empty()) {
        file = ped::BuildTxd(index, glb);
    }
    if (file.empty()) {
        file = ui::BuildStreamedDictionary(index);
    }
    if (file.empty()) {
        file = object::BuildObjectTxd(index);
    }
    return file;
}

// Runs the game's own loader over the TXD file built from content, so the
// dictionary and its parent link are set up as for a TXD from the IMG
// archives, and cooks the file for the next time the slot streams in.
bool InstallDictionary(int32_t index, game::RwStream* stream, LoadTxdFn load) {
    std::vector<uint8_t> check;
    std::vector<uint8_t> file = BuildDictionary(index, stream, check);
    if (file.empty()) {
        return false;
    }
    game::RwMemory memory = {file.data(), static_cast<uint32_t>(file.size())};
    game::RwStream* built = game::RwStreamOpen(game::kStreamMemory, game::kStreamRead, &memory);
    if (!built) {
        return false;
    }
    const bool loaded = load(index, built);
    game::RwStreamClose(built, &memory);
    if (!loaded) {
        core::Log("TXD %d: the built dictionary does not load; reading the archive", index);
        return false;
    }
    cook::SaveTarget(game::kTxdStreamingBase + index,
                     cook::WriteCooked(cook::Kind::kTextureDictionary, check, file));
    return true;
}

// A cooked dictionary in the stream: the game's loader reads its TXD part
// directly. Unknown when the stream holds something else, stale when the
// dictionary no longer fits the running game and must be built again.
enum class Cooked { kUnknown, kLoaded, kFailed, kStale };

Cooked LoadCooked(int32_t index, game::RwStream* stream, LoadTxdFn load) {
    const uint8_t* data = nullptr;
    size_t size = 0;
    cook::CookedView view;
    if (!game::MemoryStreamBytes(stream, data, size) || !cook::IsCooked(data, size)) {
        return Cooked::kUnknown;
    }
    if (!cook::ReadCooked(data, size, view) || view.kind != cook::Kind::kTextureDictionary ||
        !vehicle::CookedDictionaryCurrent(view.check, view.checkSize)) {
        return Cooked::kStale;
    }
    game::RwStreamSkip(stream, static_cast<uint32_t>(view.payloadOffset));
    return load(index, stream) ? Cooked::kLoaded : Cooked::kFailed;
}

bool LoadDictionary(int32_t index, game::RwStream* stream, LoadTxdFn load) {
    switch (LoadCooked(index, stream, load)) {
    case Cooked::kLoaded: return true;
    case Cooked::kFailed: return false;
    case Cooked::kStale: return InstallDictionary(index, nullptr, load);
    default: return InstallDictionary(index, stream, load) || load(index, stream);
    }
}

// The background cooker's builder: what the loader of the resource would
// cook after building it from content.
std::vector<uint8_t> CookResource(int32_t streamingId) {
    std::vector<uint8_t> file;
    if (streamingId < game::kTxdStreamingBase) {
        file = vehicle::CookModel(streamingId);
        return file.empty() ? ped::CookModel(streamingId) : file;
    }
    if (streamingId < game::kColBase) {
        const int32_t index = streamingId - game::kTxdStreamingBase;
        file = vehicle::CookDictionary(index);
        file = file.empty() ? ped::CookDictionary(index) : file;
        file = file.empty() ? ui::CookStreamedDictionary(index) : file;
        if (!file.empty()) {
            return file;
        }
        file = object::BuildObjectTxd(index);
        return file.empty() ? file
                            : cook::WriteCooked(cook::Kind::kTextureDictionary, {}, file);
    }
    if (streamingId >= game::kIfpBase && streamingId < game::kRrrBase) {
        return anim::CookBlock(streamingId - game::kIfpBase);
    }
    return file;
}

// Vehicle dictionaries are cooked with the names vehicle.txd provides, so the
// cooker starts once the game has loaded it.
void StartCooking() {
    if (g_backgroundCooking && game::VehicleTxd()) {
        cook::StartBackgroundCooking(&CookResource);
    }
}

bool __cdecl LoadClumpFileHook(game::RwStream* stream, uint32_t modelId) {
    StartCooking();
    const auto id = static_cast<int32_t>(modelId);
    if (vehicle::LoadClump(stream, id) || ped::LoadClump(stream, id) ||
        clothes::LoadClump(stream, id, g_loadClumpFile) || object::LoadClumpModel(id, stream)) {
        return true;
    }
    return g_loadClumpFile(stream, modelId);
}

bool __cdecl LoadTxdHook(int32_t index, game::RwStream* stream) {
    StartCooking();
    return LoadDictionary(index, stream, g_loadTxd);
}

// A dictionary built from content loads whole here; FinishLoadTxd then has
// nothing left to read.
bool __cdecl StartLoadTxdHook(int32_t index, game::RwStream* stream) {
    const Cooked cooked = LoadCooked(index, stream, g_startLoadTxd);
    if (cooked == Cooked::kLoaded || cooked == Cooked::kFailed) {
        return cooked == Cooked::kLoaded;
    }
    if (InstallDictionary(index, cooked == Cooked::kStale ? nullptr : stream, g_loadTxd)) {
        g_awaitingFinish.insert(index);
        return true;
    }
    return cooked == Cooked::kUnknown && g_startLoadTxd(index, stream);
}

bool __cdecl FinishLoadTxdHook(int32_t index, game::RwStream* stream) {
    if (g_awaitingFinish.erase(index) != 0) {
        return true;
    }
    const uint8_t* data = nullptr;
    size_t size = 0;
    cook::CookedView view;
    if (game::MemoryStreamBytes(stream, data, size) && cook::ReadCooked(data, size, view)) {
        game::RwStreamSkip(stream, static_cast<uint32_t>(view.payloadOffset));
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
    // The conversion hook applies cooked files to their resources as they are
    // written.
    if (created == std::size(hooks) && CreateConvertHook()) {
        return true;
    }
    for (size_t i = 0; i < created; ++i) {
        core::RemoveHook(hooks[i].site);
    }
    core::Log("streaming hooks not installed");
    return false;
}

void DisableBackgroundCooking() {
    g_backgroundCooking = false;
}

}  // namespace streaming
