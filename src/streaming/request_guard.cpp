#include "streaming/request_guard.h"

#include "core/hook.h"
#include "core/log.h"
#include "game/addresses.h"
#include "game/loader_addresses.h"
#include "registry/content_scan.h"

#include <mutex>
#include <set>

namespace streaming {
namespace {

using RequestModelFunction = void(__cdecl*)(int32_t, int32_t);

constexpr uint8_t kLoadStateNotLoaded = 0;

RequestModelFunction g_requestModel = nullptr;
std::mutex g_mutex;
std::set<int32_t> g_unavailable;
std::set<int32_t> g_reported;

const uint8_t* Info(int32_t id) {
    return reinterpret_cast<const uint8_t*>(game::kStreamingInfo +
                                            static_cast<size_t>(id) * game::kStreamingInfoSize);
}

// The name of the resource range, for the log.
const char* RangeName(int32_t id) {
    return id < game::kTxdBase    ? "model"
           : id < game::kColBase  ? "texture dictionary"
           : id < game::kIplBase  ? "collision file"
           : id < game::kDatBase  ? "IPL file"
           : id < game::kIfpBase  ? "path node file"
           : id < game::kRrrBase  ? "animation block"
           : id < game::kScmBase  ? "car recording"
                                  : "streamed script";
}

void __cdecl RequestModelHook(int32_t id, int32_t flags) {
    if (registry::ActiveContent() && id >= 0 && id < game::kStreamingInfoCount &&
        Info(id)[game::kInfoLoadState] == kLoadStateNotLoaded) {
        const bool noFile = *reinterpret_cast<const uint32_t*>(Info(id) + game::kInfoCdSize) == 0;
        std::lock_guard<std::mutex> lock(g_mutex);
        if (noFile || g_unavailable.count(id) != 0) {
            if (g_reported.insert(id).second) {
                core::Log("streaming: ERROR: %s %d has %s; it is not loaded", RangeName(id), id,
                          noFile ? "no file in any layer" : "no copy that builds");
            }
            return;
        }
    }
    g_requestModel(id, flags);
}

}  // namespace

bool CreateRequestGuardHook() {
    return core::CreateHook(game::kGameFunctions[game::kRequestModel],
                            reinterpret_cast<void*>(&RequestModelHook),
                            reinterpret_cast<void**>(&g_requestModel), true);
}

void MarkUnavailable(int32_t streamingId, const char* what) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_unavailable.insert(streamingId).second) {
        core::Log("streaming: ERROR: %s %d: no layer's copy builds; it is not loaded", what,
                  streamingId);
    }
}

}  // namespace streaming
