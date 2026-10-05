#include "streaming/streaming_hooks.h"

#include "anim/load_hook.h"
#include "clothes/clothes_loader.h"
#include "core/hook.h"
#include "core/log.h"
#include "cutscene/named_models.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/rw_api.h"
#include "game/rw_types.h"
#include "model/gltf_document.h"
#include "native/background_build.h"
#include "native/native_file.h"
#include "native/native_store.h"
#include "object/object_loader.h"
#include "object/object_txd.h"
#include "ped/ped_loader.h"
#include "registry/content_scan.h"
#include "streaming/convert_hook.h"
#include "streaming/request_guard.h"
#include "ui/dictionary_hooks.h"
#include "vehicle/vehicle_loader.h"
#include "vfs/content_index.h"
#include "vfs/dictionary_owner.h"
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
bool g_backgroundBuild = true;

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
        file = cutscene::BuildNamedTxd(index);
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
// dictionary and its parent link are set up as for a vanilla TXD, and stores
// the file for the next time the slot streams in.
bool InstallDictionary(int32_t index, game::RwStream* stream, LoadTxdFn load) {
    std::vector<uint8_t> check;
    std::vector<uint8_t> file = BuildDictionary(index, stream, check);
    if (file.empty()) {
        return false;
    }
    const bool loaded = vfs::LoadFromMemory(file, [index, load](game::RwStream* built) {
        return load(index, built);
    });
    if (!loaded) {
        core::Log("TXD %d: the built dictionary does not load", index);
        return false;
    }
    native::SaveTarget(game::kTxdStreamingBase + index,
                       native::WriteNativeFile(native::Kind::kTextureDictionary, check, file));
    return true;
}

// The served model whose own or paintjob dictionary a slot is: its only
// user, or the vehicle or ped whose upgrade parts or objects share it
// (vfs/dictionary_owner.h); -1 when a user has no content or only objects
// share it.
int32_t DictionaryOwner(int32_t index) {
    std::vector<vfs::DictionaryUser> users;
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
        const registry::Asset* asset = uses ? registry::ServedAsset(id) : nullptr;
        if (uses && !asset) {
            return -1;
        }
        if (asset) {
            users.push_back({id, asset->type});
        }
    }
    const vfs::DictionaryUser* owner = vfs::SlotOwner(users);
    return owner && (users.size() == 1 || vfs::OwnsDictionary(owner->type)) ? owner->modelId
                                                                            : -1;
}

// The copy a resource was built from failed: it is marked failed, so later
// starts begin at the next copy, and the resources of the model write to the
// next copy's names. Always true, so it chains in a loop condition.
bool FailCopy(int32_t streamingId) {
    native::FailTarget(streamingId);
    return true;
}

// A dictionary built from content: the selected layer's glb, then the lower
// layers' copies of the owning asset (format.md 2.2), each stored under its
// own name.
bool InstallFromContent(int32_t index, game::RwStream* stream, LoadTxdFn load) {
    if (InstallDictionary(index, stream, load)) {
        return true;
    }
    const int32_t streamingId = game::kTxdStreamingBase + index;
    const int32_t owner = vfs::IsBound(streamingId) ? DictionaryOwner(index) : -1;
    while (owner >= 0 && FailCopy(streamingId) && vfs::UseLowerLayer(owner)) {
        if (InstallDictionary(index, nullptr, load)) {
            return true;
        }
    }
    return false;
}

// A native dictionary in the stream: the game's loader reads its TXD part
// directly. Unknown when the stream holds something else, stale when the
// dictionary no longer fits the running game and must be built again.
enum class NativeLoad { kUnknown, kLoaded, kFailed, kStale };

NativeLoad LoadNative(int32_t index, game::RwStream* stream, LoadTxdFn load) {
    const uint8_t* data = nullptr;
    size_t size = 0;
    native::FileView view;
    if (!game::MemoryStreamBytes(stream, data, size) || !native::IsNativeFile(data, size)) {
        return NativeLoad::kUnknown;
    }
    if (!native::ReadNativeFile(data, size, view) ||
        view.kind != native::Kind::kTextureDictionary ||
        !vehicle::NativeDictionaryCurrent(view.check, view.checkSize)) {
        return NativeLoad::kStale;
    }
    game::RwStreamSkip(stream, static_cast<uint32_t>(view.payloadOffset));
    return load(index, stream) ? NativeLoad::kLoaded : NativeLoad::kFailed;
}

// A slot that streams from the virtual image and builds from no content copy
// is not loaded and not requested again; any other slot (a dictionary
// another plugin streams) reads the stream as usual.
bool LoadDictionary(int32_t index, game::RwStream* stream, LoadTxdFn load) {
    const NativeLoad loaded = LoadNative(index, stream, load);
    if (loaded == NativeLoad::kLoaded || loaded == NativeLoad::kFailed) {
        return loaded == NativeLoad::kLoaded;
    }
    if (InstallFromContent(index, loaded == NativeLoad::kStale ? nullptr : stream, load)) {
        return true;
    }
    if (vfs::IsBound(game::kTxdStreamingBase + index)) {
        MarkUnavailable(game::kTxdStreamingBase + index, "texture dictionary");
        return false;
    }
    return load(index, stream);
}

// The background builder's work: the native file the loader of the resource
// would write after building it from content. Models loaded by name have
// negative IDs (native_store.h).
std::vector<uint8_t> BuildNativeResource(int32_t streamingId) {
    std::vector<uint8_t> file;
    if (streamingId < 0) {
        return cutscene::BuildNativeNamedModel(streamingId);
    }
    if (streamingId < game::kTxdStreamingBase) {
        file = vehicle::BuildNativeModel(streamingId);
        file = file.empty() ? ped::BuildNativeModel(streamingId) : file;
        return file.empty() ? object::BuildNativeModel(streamingId) : file;
    }
    if (streamingId < game::kColBase) {
        const int32_t index = streamingId - game::kTxdStreamingBase;
        file = vehicle::BuildNativeDictionary(index);
        file = file.empty() ? ped::BuildNativeDictionary(index) : file;
        file = file.empty() ? ui::BuildNativeStreamedDictionary(index) : file;
        if (!file.empty()) {
            return file;
        }
        file = cutscene::BuildNamedTxd(index);
        file = file.empty() ? object::BuildObjectTxd(index) : file;
        return file.empty() ? file
                            : native::WriteNativeFile(native::Kind::kTextureDictionary, {}, file);
    }
    if (streamingId >= game::kIfpBase && streamingId < game::kRrrBase) {
        return anim::BuildNativeBlock(streamingId - game::kIfpBase);
    }
    return file;
}

// Vehicle dictionaries are built with the names vehicle.txd provides, so the
// builder starts once the game has loaded it.
void StartBuilder() {
    if (g_backgroundBuild && game::VehicleTxd()) {
        native::StartBackgroundBuild(&BuildNativeResource);
    }
}

bool LoadServedClump(game::RwStream* stream, int32_t id) {
    return vehicle::LoadClump(stream, id) || ped::LoadClump(stream, id) ||
           cutscene::LoadNamedClump(stream, id) || clothes::LoadClump(stream, id) ||
           object::LoadClumpModel(id, stream);
}

// A glb that cannot be built falls back to the lower layers' copies, read
// from their files and each stored under its own name (format.md 2.2); a
// model no copy builds is not loaded and not requested again.
bool __cdecl LoadClumpFileHook(game::RwStream* stream, uint32_t modelId) {
    StartBuilder();
    const auto id = static_cast<int32_t>(modelId);
    if (LoadServedClump(stream, id)) {
        return true;
    }
    if (!vfs::IsBound(id)) {
        return g_loadClumpFile(stream, modelId);
    }
    while (FailCopy(id) && vfs::UseLowerLayer(id)) {
        if (LoadServedClump(nullptr, id)) {
            return true;
        }
    }
    MarkUnavailable(id, "model");
    return false;
}

bool __cdecl LoadTxdHook(int32_t index, game::RwStream* stream) {
    StartBuilder();
    return LoadDictionary(index, stream, g_loadTxd);
}

// A dictionary built from content loads whole here; FinishLoadTxd then has
// nothing left to read.
bool __cdecl StartLoadTxdHook(int32_t index, game::RwStream* stream) {
    const NativeLoad loaded = LoadNative(index, stream, g_startLoadTxd);
    if (loaded == NativeLoad::kLoaded || loaded == NativeLoad::kFailed) {
        return loaded == NativeLoad::kLoaded;
    }
    if (!InstallFromContent(index, loaded == NativeLoad::kStale ? nullptr : stream, g_loadTxd)) {
        if (!vfs::IsBound(game::kTxdStreamingBase + index)) {
            return g_startLoadTxd(index, stream);
        }
        MarkUnavailable(game::kTxdStreamingBase + index, "texture dictionary");
        return false;
    }
    g_awaitingFinish.insert(index);
    return true;
}

bool __cdecl FinishLoadTxdHook(int32_t index, game::RwStream* stream) {
    if (g_awaitingFinish.erase(index) != 0) {
        return true;
    }
    const uint8_t* data = nullptr;
    size_t size = 0;
    native::FileView view;
    if (game::MemoryStreamBytes(stream, data, size) && native::ReadNativeFile(data, size, view)) {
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
    // The conversion hook applies native files to their resources as they are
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

void DisableBackgroundBuild() {
    g_backgroundBuild = false;
}

}  // namespace streaming
