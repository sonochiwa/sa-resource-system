#include "ui/dictionary_hooks.h"

#include "core/log.h"
#include "core/module.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/loader_addresses.h"
#include "game/rw_api.h"
#include "game/rw_types.h"
#include "game/ui_addresses.h"
#include "native/native_file.h"
#include "native/native_store.h"
#include "ui/set_dictionary.h"
#include "ui/texture_sets.h"
#include "vfs/virtual_image.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <string>

namespace ui {
namespace {

using LoadTxdFileFunction = bool(__cdecl*)(int32_t, const char*);
using LoadTexDictionaryFunction = game::RwTexDictionary*(__cdecl*)(const char*);
using LoadTxdStreamFunction = bool(__cdecl*)(int32_t, game::RwStream*);
using StreamReadFunction = game::RwTexDictionary*(__cdecl*)(game::RwStream*);
using FindTxdSlotFunction = int32_t(__cdecl*)(const char*);

LoadTxdFileFunction g_loadTxdFile = nullptr;
LoadTexDictionaryFunction g_loadTexDictionary = nullptr;

// Set once the hooks exist, so the game functions they call are verified.
bool g_active = false;
// Streamed dictionaries by TXD slot, filled once maps/streaming.json has
// registered their slots.
std::map<int32_t, const TextureSet*> g_streamedSlots;
bool g_streamedSlotsBound = false;

// The path relative to the game directory of a file the game opens, which
// may be relative to CFileMgr's directory. The OS directory can differ
// when an original folder has been removed after conversion.
bool RelativeGamePath(const char* path, std::string& relative) {
    wchar_t wide[MAX_PATH] = {};
    wchar_t full[MAX_PATH] = {};
    if (!path || !*path) {
        return false;
    }
    std::string resolved(path);
    if (resolved.front() != '\\' && resolved.front() != '/' &&
        (resolved.size() < 2 || resolved[1] != ':')) {
        const char* directory = reinterpret_cast<const char*>(game::kFileMgrDirectory);
        const size_t length = strnlen(directory, game::kFileMgrDirectorySize);
        if (length == game::kFileMgrDirectorySize) {
            return false;
        }
        resolved.insert(0, directory, length);
    }
    if (MultiByteToWideChar(CP_ACP, 0, resolved.c_str(), -1, wide, MAX_PATH) == 0) {
        return false;
    }
    const DWORD length = GetFullPathNameW(wide, MAX_PATH, full, nullptr);
    const std::wstring root = core::GameDirectory() + L"\\";
    if (length == 0 || length >= MAX_PATH || length <= root.size() ||
        _wcsnicmp(full, root.c_str(), root.size()) != 0) {
        return false;
    }
    relative = core::Narrow(std::wstring(full + root.size(), length - root.size()));
    return true;
}

const TextureSet* SetForPath(const char* path) {
    std::string relative;
    return RelativeGamePath(path, relative) ? FindByFile(relative) : nullptr;
}

// The game's own reader creates the textures, as for the TXD file.
bool LoadTxdFromMemory(int32_t index, const uint8_t* data, size_t size) {
    game::RwMemory memory = {data, static_cast<uint32_t>(size)};
    game::RwStream* stream = game::RwStreamOpen(game::kStreamMemory, game::kStreamRead, &memory);
    if (!stream) {
        return false;
    }
    const auto loadTxd = reinterpret_cast<LoadTxdStreamFunction>(game::kLoadTxd.address);
    const bool loaded = loadTxd(index, stream);
    game::RwStreamClose(stream, &memory);
    return loaded;
}

game::RwTexDictionary* ReadDictionaryFromMemory(const uint8_t* data, size_t size) {
    game::RwMemory memory = {data, static_cast<uint32_t>(size)};
    game::RwStream* stream = game::RwStreamOpen(game::kStreamMemory, game::kStreamRead, &memory);
    if (!stream) {
        return nullptr;
    }
    game::RwTexDictionary* dictionary = nullptr;
    if (game::RwStreamFindChunk(stream, game::kChunkTexDictionary, nullptr, nullptr)) {
        const auto read =
            reinterpret_cast<StreamReadFunction>(game::kTexDictionaryGtaStreamRead.address);
        dictionary = read(stream);
    }
    game::RwStreamClose(stream, &memory);
    return dictionary;
}

bool __cdecl LoadTxdFileHook(int32_t index, const char* path) {
    if (const TextureSet* set = SetForPath(path)) {
        std::vector<uint8_t> file;
        size_t offset = 0;
        if (ReadSetDictionary(*set, file, offset) &&
            LoadTxdFromMemory(index, file.data() + offset, file.size() - offset)) {
            core::Log("ui: %s (slot %d) built from %s", path, index, set->path.c_str());
            return true;
        }
        core::Log("ui: ERROR: %s: the folder %s does not build; the dictionary is not loaded",
                  path, set->path.c_str());
        return false;
    }
    return g_loadTxdFile(index, path);
}

game::RwTexDictionary* __cdecl LoadTexDictionaryHook(const char* path) {
    if (const TextureSet* set = SetForPath(path)) {
        std::vector<uint8_t> file;
        size_t offset = 0;
        game::RwTexDictionary* dictionary =
            ReadSetDictionary(*set, file, offset)
                ? ReadDictionaryFromMemory(file.data() + offset, file.size() - offset)
                : nullptr;
        if (dictionary) {
            core::Log("ui: %s built from %s", path, set->path.c_str());
            return dictionary;
        }
        core::Log("ui: ERROR: %s: the folder %s does not build; the dictionary is not loaded",
                  path, set->path.c_str());
        return nullptr;
    }
    return g_loadTexDictionary(path);
}

// Binds the streamed folders to their slots once the streaming order has
// registered any of them; until then no slot is a streamed folder's.
void BindStreamedSlots() {
    const auto findTxdSlot = reinterpret_cast<FindTxdSlotFunction>(game::kFindTxdSlot.address);
    std::map<int32_t, const TextureSet*> slots;
    std::vector<const TextureSet*> unbound;
    for (const TextureSet* set : StreamedSets()) {
        const int32_t slot = findTxdSlot(set->slotName.c_str());
        if (slot >= 0) {
            slots.emplace(slot, set);
        } else {
            unbound.push_back(set);
        }
    }
    if (slots.empty()) {
        return;
    }
    for (const TextureSet* set : unbound) {
        core::Log("ui: %s: the game has no TXD slot %s; the folder is not used", set->path.c_str(),
                  set->slotName.c_str());
    }
    core::Log("ui: %u streamed texture folders bound to their slots",
              static_cast<unsigned>(slots.size()));
    g_streamedSlots = std::move(slots);
    g_streamedSlotsBound = true;
}

}  // namespace

bool CreateDictionaryHooks() {
    const core::PatternSite* called[] = {&game::kTexDictionaryGtaStreamRead, &game::kFindTxdSlot,
                                       &game::kFileMgrSetDir};
    for (const core::PatternSite* site : called) {
        if (!core::VerifyPattern(*site)) {
            core::Log("ui: texture folder hooks not installed");
            return false;
        }
    }
    if (!core::VerifySite(game::kLoadTxd) ||
        !core::CreatePatternHook(game::kLoadTxdFile, reinterpret_cast<void*>(&LoadTxdFileHook),
                                 reinterpret_cast<void**>(&g_loadTxdFile))) {
        core::Log("ui: texture folder hooks not installed");
        return false;
    }
    if (!core::CreatePatternHook(game::kLoadTexDictionary,
                                 reinterpret_cast<void*>(&LoadTexDictionaryHook),
                                 reinterpret_cast<void**>(&g_loadTexDictionary))) {
        core::RemovePatternHook(game::kLoadTxdFile);
        core::Log("ui: texture folder hooks not installed");
        return false;
    }
    g_active = true;
    return true;
}

bool DictionaryHooksCreated() {
    return g_active;
}

size_t BindStreamedDictionaries() {
    if (!g_active) {
        return 0;
    }
    if (!g_streamedSlotsBound) {
        BindStreamedSlots();
    }
    size_t bound = 0;
    for (const auto& [slot, set] : g_streamedSlots) {
        const int32_t streamingId = game::kTxdBase + slot;
        const std::string name = SetNativeName(*set);
        const uint64_t stamp = SetNativeStamp(*set);
        // Without a native file the slot streams the folder's smallest PNG
        // file; the TXD loader ignores those bytes and builds the folder.
        const auto smallest = std::min_element(
            set->files.begin(), set->files.end(),
            [](const TextureFile& a, const TextureFile& b) { return a.size < b.size; });
        native::StoredFile stored;
        if (native::Find(name, stamp, stored) &&
            vfs::BindFile(streamingId, stored.path, stored.size) != 0) {
            ++bound;
        } else if (smallest == set->files.end() ||
                   vfs::BindFile(streamingId, smallest->path, smallest->size) == 0) {
            core::Log("ui: ERROR: %s has no file to stream; the dictionary is not loaded",
                      set->path.c_str());
        }
        native::SetTarget(streamingId, name, stamp);
    }
    return bound;
}

std::vector<uint8_t> BuildNativeStreamedDictionary(int32_t txdIndex) {
    const auto found = g_streamedSlots.find(txdIndex);
    if (!g_active || found == g_streamedSlots.end()) {
        return {};
    }
    const std::vector<uint8_t> file = BuildSetDictionary(*found->second);
    return file.empty() ? file
                        : native::WriteNativeFile(native::Kind::kTextureDictionary, {}, file);
}

std::vector<uint8_t> BuildStreamedDictionary(int32_t txdIndex) {
    if (!g_active) {
        return {};
    }
    if (!g_streamedSlotsBound) {
        BindStreamedSlots();
    }
    auto found = g_streamedSlots.find(txdIndex);
    if (found == g_streamedSlots.end()) {
        return {};
    }
    return BuildSetDictionary(*found->second);
}

}  // namespace ui
