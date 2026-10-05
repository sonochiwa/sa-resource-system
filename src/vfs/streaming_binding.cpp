#include "vfs/streaming_binding.h"

#include "anim/anim_blocks.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "cutscene/named_models.h"
#include "game/loader_addresses.h"
#include "registry/content_scan.h"
#include "ui/dictionary_hooks.h"
#include "vfs/data_binding.h"
#include "vfs/image_list.h"
#include "vfs/model_binding.h"
#include "vfs/stream_reader.h"
#include "vfs/virtual_image.h"

#include <algorithm>

namespace vfs {
namespace {

using LoadCdDirectoryFunction = void(__cdecl*)();

// The vanilla buffer (the largest IMG entry, 1263 sectors, which Init2 rounds
// up to even). CClothesBuilder uses the whole buffer as scratch space, so it
// never shrinks below that.
constexpr uint32_t kMinimumBufferSectors = 1263;

LoadCdDirectoryFunction g_loadCdDirectory = nullptr;

// Functions the binding calls; checked before any hook is created.
constexpr const core::PatternSite* kCalledFunctions[] = {
    &game::kFindTxdSlot,  &game::kAddTxdSlot,  &game::kFindIplSlot, &game::kAddIplSlot,
    &game::kRegisterRecordingFile, &game::kRegisterScript,
};

uint8_t* Info(int32_t id) {
    return reinterpret_cast<uint8_t*>(game::kStreamingInfo + id * game::kStreamingInfoSize);
}

template <typename T>
T Read(const uint8_t* base, size_t offset) {
    return *reinterpret_cast<const T*>(base + offset);
}

// RequestModelStream reads a resource and the chain of its successors on
// the CD in one go, assuming they follow each other in one file. After
// rebinding, a successor may live elsewhere; such links are cut.
size_t CutBrokenChains() {
    size_t cut = 0;
    for (int32_t id = 0; id < game::kStreamingInfoCount; ++id) {
        uint8_t* info = Info(id);
        const int16_t next = Read<int16_t>(info, game::kInfoNextOnCd);
        if (next < 0 || next >= game::kStreamingInfoCount) {
            continue;
        }
        const uint8_t* successor = Info(next);
        const bool contiguous =
            Read<uint8_t>(successor, game::kInfoImage) == Read<uint8_t>(info, game::kInfoImage) &&
            Read<uint32_t>(successor, game::kInfoCdPosition) ==
                Read<uint32_t>(info, game::kInfoCdPosition) +
                    Read<uint32_t>(info, game::kInfoCdSize);
        if (!contiguous) {
            *reinterpret_cast<int16_t*>(info + game::kInfoNextOnCd) = -1;
            ++cut;
        }
    }
    return cut;
}

void __cdecl LoadCdDirectoryHook() {
    g_loadCdDirectory();
    const registry::Content* content = registry::ActiveContent();
    if (!content || !ReserveVirtualImage()) {
        core::Log("vfs: ERROR: no content is active; the game has nothing to stream");
        return;
    }
    StreamingOrder order;
    ReadStreamingOrder(*content, order);
    const OrderCounts registered = RegisterStreamingOrder(order);
    const ModelBindingCounts models = BindServedModels(*content);
    const DataBindingCounts data = BindStreamedData(*content, order.resources);
    const size_t animations = anim::BindAnimationBlocks(*content);
    cutscene::BindNamedModels(*content);
    const size_t folders = ui::BindStreamedDictionaries();
    const size_t cut = CutBrokenChains();
    auto& bufferSize = *reinterpret_cast<uint32_t*>(game::kStreamingBufferSize);
    bufferSize = std::max(kMinimumBufferSectors, LargestSectorCount());
    core::Log("vfs: %u texture dictionaries (%u new) and %u animation blocks registered in "
              "the order of maps/streaming.json",
              static_cast<unsigned>(registered.dictionaries),
              static_cast<unsigned>(registered.newDictionaries),
              static_cast<unsigned>(registered.animationBlocks));
    core::Log("vfs: streamed from the virtual image: %u models, %u texture dictionaries, %u "
              "paintjobs, %u IPL, %u path, %u collision, %u recording, %u script and %u "
              "animation files",
              static_cast<unsigned>(models.models), static_cast<unsigned>(models.dictionaries),
              static_cast<unsigned>(models.paintjobs), static_cast<unsigned>(data.ipls),
              static_cast<unsigned>(data.paths), static_cast<unsigned>(data.collisions),
              static_cast<unsigned>(data.recordings), static_cast<unsigned>(data.scripts),
              static_cast<unsigned>(animations));
    core::Log("vfs: %u models and dictionaries and %u texture folders read native files",
              static_cast<unsigned>(models.nativeFiles), static_cast<unsigned>(folders));
    core::Log("vfs: %u texture dictionaries shared with models without content; %u CD chains "
              "cut; streaming buffer %u sectors",
              static_cast<unsigned>(models.sharedDictionaries), static_cast<unsigned>(cut),
              bufferSize);
}

}  // namespace

bool CreateStreamingHooks() {
    for (const core::PatternSite* site : kCalledFunctions) {
        if (!core::VerifyPattern(*site)) {
            core::Log("vfs: streaming hooks not installed");
            return false;
        }
    }
    if (!core::CreatePatternHook(game::kLoadCdDirectory,
                                 reinterpret_cast<void*>(&LoadCdDirectoryHook),
                                 reinterpret_cast<void**>(&g_loadCdDirectory))) {
        core::Log("vfs: streaming hooks not installed");
        return false;
    }
    if (!CreateReaderHook() || !CreateColSlotHook() || !CreateImageListHook()) {
        core::RemovePatternHook(game::kAddColSlot);
        core::RemovePatternHook(game::kCdStreamRead);
        core::RemovePatternHook(game::kLoadCdDirectory);
        core::Log("vfs: streaming hooks not installed");
        return false;
    }
    return true;
}

}  // namespace vfs
