#include "vfs/image_list.h"

#include "anim/anim_blocks.h"
#include "core/file.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/anim_addresses.h"
#include "game/loader_addresses.h"
#include "vfs/stream_probe.h"
#include "vfs/streaming_order.h"

#include <cstring>
#include <string>
#include <vector>

namespace vfs {
namespace {

using GameFunction = void(__cdecl*)();
using NameFunction = int32_t(__cdecl*)(const char*);
using AssignRemapFunction = void(__cdecl*)(const char*, int16_t);

constexpr char kOrderFile[] = "maps/streaming.json";
// The scan normally ends long before the player starts a game; this only
// bounds a pathological wait (as the level hooks do).
constexpr uint32_t kScanTimeoutMilliseconds = 120000;

GameFunction g_initImageList = nullptr;

template <typename Function>
Function Call(const core::PatternSite& site) {
    return reinterpret_cast<Function>(site.address);
}

void __cdecl InitImageListHook() {
    if (!registry::ActivateContent(kScanTimeoutMilliseconds)) {
        g_initImageList();
        return;
    }
    for (size_t i = 0; i < game::kStreamingFileCount; ++i) {
        std::memset(reinterpret_cast<void*>(game::kStreamingFiles + i * game::kStreamingFileSize),
                    0, game::kStreamingFileSize);
    }
    RestoreOverlappedReads();
    core::Log("vfs: no IMG archive is opened; every resource streams from the content");
}

bool ReadOrder(const registry::Content& content, StreamingOrder& order) {
    const FileEntry* file = content.files.Find(kOrderFile);
    std::vector<uint8_t> bytes;
    std::string error = "no layer has it";
    if (file && core::ReadWholeFile(file->physical, bytes) &&
        ParseStreamingOrder(std::string(bytes.begin(), bytes.end()), order, error)) {
        return true;
    }
    core::Log("vfs: ERROR: %s: %s; texture dictionaries and animation blocks are numbered "
              "in content order, which saves of the vanilla game do not share",
              kOrderFile, error.c_str());
    return false;
}

}  // namespace

bool CreateImageListHook() {
    return core::CreatePatternHook(game::kInitImageList,
                                   reinterpret_cast<void*>(&InitImageListHook),
                                   reinterpret_cast<void**>(&g_initImageList));
}

OrderCounts RegisterStreamingOrder(const registry::Content& content) {
    OrderCounts counts;
    StreamingOrder order;
    if (!ReadOrder(content, order)) {
        return counts;
    }
    // As LoadCdDirectory does for each TXD entry: the slot of that name or a
    // new one, then the vehicle remap binding of a name like "<model><n>".
    for (const std::string& name : order.textureDictionaries) {
        int32_t slot = Call<NameFunction>(game::kFindTxdSlot)(name.c_str());
        if (slot < 0) {
            slot = Call<NameFunction>(game::kAddTxdSlot)(name.c_str());
            ++counts.newDictionaries;
        }
        if (slot < 0) {
            core::Log("vfs: ERROR: texture dictionary %s: the pool is full", name.c_str());
            continue;
        }
        Call<AssignRemapFunction>(game::kAssignRemapTxd)(name.c_str(),
                                                         static_cast<int16_t>(slot));
        ++counts.dictionaries;
    }
    for (const std::string& name : order.animationBlocks) {
        if (anim::FindBlockIndex(name.c_str()) < 0 &&
            Call<NameFunction>(game::kRegisterAnimBlock)(name.c_str()) >= 0) {
            ++counts.animationBlocks;
        }
    }
    return counts;
}

}  // namespace vfs
