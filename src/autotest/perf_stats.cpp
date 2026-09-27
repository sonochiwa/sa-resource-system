#include "autotest/perf_stats.h"

#include "core/log.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/test_addresses.h"
#include "streaming/convert_hook.h"
#include "vfs/stream_reader.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <numeric>
#include <utility>

namespace autotest {
namespace {

enum Kind : uint8_t {
    kVehicleModel,
    kVehicleTxd,
    kPedModel,
    kPedTxd,
    kOtherModel,
    kOtherTxd,
    kRadarTxd,
    kAnimation,
    kCollision,
    kOtherData,
    kVirtualRead,
    kKindCount,
};

constexpr const char* kKindNames[kKindCount] = {
    "vehicle dff", "vehicle txd", "ped dff",   "ped txd",       "other dff",   "other txd",
    "radar txd",   "ifp",         "col",       "other data",    "vfs read",
};

constexpr int32_t kModelCount = 20000;
constexpr int32_t kTxdSlotCount = 5000;
constexpr int kRadarTiles = 144;
constexpr size_t kSlowestLogged = 8;
constexpr double kFrame60 = 1000.0 / 60.0;
constexpr double kFrame30 = 1000.0 / 30.0;

struct Sample {
    int32_t id;
    double milliseconds;
};

using FindTxdSlotFunction = int32_t(__cdecl*)(const char*);
using DrawPrimitiveFunction = long(__stdcall*)(void*, uint32_t, uint32_t, uint32_t);
using DrawIndexedFunction = long(__stdcall*)(void*, uint32_t, int32_t, uint32_t, uint32_t,
                                             uint32_t, uint32_t);
using DrawPrimitiveUpFunction = long(__stdcall*)(void*, uint32_t, uint32_t, const void*,
                                                 uint32_t);
using DrawIndexedUpFunction = long(__stdcall*)(void*, uint32_t, uint32_t, uint32_t, uint32_t,
                                               const void*, uint32_t, const void*, uint32_t);

std::vector<Sample> g_samples[kKindCount];
std::vector<uint8_t> g_txdKind;
bool g_recording = false;
double g_millisecondsPerTick = 0.0;
uint32_t g_drawCalls = 0;
DrawPrimitiveFunction g_drawPrimitive = nullptr;
DrawIndexedFunction g_drawIndexed = nullptr;
DrawPrimitiveUpFunction g_drawPrimitiveUp = nullptr;
DrawIndexedUpFunction g_drawIndexedUp = nullptr;

Kind ModelKind(int32_t id) {
    void* modelInfo = game::ModelInfo(id);
    if (modelInfo && game::IsVehicleModel(modelInfo)) {
        return kVehicleModel;
    }
    return modelInfo && game::IsPedModel(modelInfo) ? kPedModel : kOtherModel;
}

Kind KindOf(int32_t id) {
    if (id < game::kTxdBase) {
        return ModelKind(id);
    }
    if (id < game::kColBase) {
        const int32_t slot = id - game::kTxdBase;
        return slot < kTxdSlotCount ? static_cast<Kind>(g_txdKind[slot]) : kOtherTxd;
    }
    if (id < game::kIplBase) {
        return kCollision;
    }
    return id >= game::kIfpBase && id < game::kRrrBase ? kAnimation : kOtherData;
}

void MarkSlot(int32_t slot, Kind kind) {
    if (slot >= 0 && slot < kTxdSlotCount && g_txdKind[slot] == kOtherTxd) {
        g_txdKind[slot] = kind;
    }
}

void ClassifySlots() {
    g_txdKind.assign(kTxdSlotCount, kOtherTxd);
    for (int32_t id = 0; id < kModelCount; ++id) {
        void* modelInfo = game::ModelInfo(id);
        if (!modelInfo) {
            continue;
        }
        if (game::IsVehicleModel(modelInfo)) {
            MarkSlot(game::ModelTxdIndex(modelInfo), kVehicleTxd);
            for (size_t i = 0; i < game::kVehicleRemapCount; ++i) {
                MarkSlot(game::RemapTxdSlot(modelInfo, i), kVehicleTxd);
            }
        } else if (game::IsPedModel(modelInfo)) {
            MarkSlot(game::ModelTxdIndex(modelInfo), kPedTxd);
        }
    }
    const auto findTxdSlot = reinterpret_cast<FindTxdSlotFunction>(game::kFindTxdSlot.address);
    for (int tile = 0; tile < kRadarTiles; ++tile) {
        char name[16];
        std::snprintf(name, sizeof(name), "radar%02d", tile);
        MarkSlot(findTxdSlot(name), kRadarTxd);
    }
}

void __cdecl OnConvert(int32_t streamingId, int64_t ticks) {
    if (g_recording) {
        g_samples[KindOf(streamingId)].push_back(
            {streamingId, static_cast<double>(ticks) * g_millisecondsPerTick});
    }
}

void __cdecl OnRead(int64_t ticks) {
    if (g_recording) {
        g_samples[kVirtualRead].push_back({-1, static_cast<double>(ticks) * g_millisecondsPerTick});
    }
}

double Percentile(const std::vector<double>& sorted, double fraction) {
    if (sorted.empty()) {
        return 0.0;
    }
    const size_t index = static_cast<size_t>(fraction * static_cast<double>(sorted.size() - 1) + 0.5);
    return sorted[std::min(index, sorted.size() - 1)];
}

long __stdcall DrawPrimitiveHook(void* device, uint32_t type, uint32_t start, uint32_t count) {
    ++g_drawCalls;
    return g_drawPrimitive(device, type, start, count);
}

long __stdcall DrawIndexedHook(void* device, uint32_t type, int32_t base, uint32_t minIndex,
                               uint32_t vertices, uint32_t start, uint32_t count) {
    ++g_drawCalls;
    return g_drawIndexed(device, type, base, minIndex, vertices, start, count);
}

long __stdcall DrawPrimitiveUpHook(void* device, uint32_t type, uint32_t count, const void* data,
                                   uint32_t stride) {
    ++g_drawCalls;
    return g_drawPrimitiveUp(device, type, count, data, stride);
}

long __stdcall DrawIndexedUpHook(void* device, uint32_t type, uint32_t minIndex,
                                 uint32_t vertices, uint32_t count, const void* indices,
                                 uint32_t format, const void* data, uint32_t stride) {
    ++g_drawCalls;
    return g_drawIndexedUp(device, type, minIndex, vertices, count, indices, format, data,
                           stride);
}

}  // namespace

void StartLoadTiming() {
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    g_millisecondsPerTick = 1000.0 / static_cast<double>(frequency.QuadPart);
    ClassifySlots();
    streaming::SetConvertObserver(&OnConvert);
    vfs::SetReadObserver(&OnRead);
}

void SetLoadRecording(bool recording) {
    g_recording = recording;
}

void LogLoadSummary(const char* phase) {
    for (int kind = 0; kind < kKindCount; ++kind) {
        std::vector<Sample>& samples = g_samples[kind];
        if (samples.empty()) {
            continue;
        }
        std::vector<double> sorted;
        for (const Sample& sample : samples) {
            sorted.push_back(sample.milliseconds);
        }
        std::sort(sorted.begin(), sorted.end());
        core::Log("perf: %s loads %s: %u, median %.3f ms, p95 %.3f ms, max %.3f ms, total "
                  "%.1f ms",
                  phase, kKindNames[kind], static_cast<unsigned>(sorted.size()),
                  Percentile(sorted, 0.5), Percentile(sorted, 0.95), sorted.back(),
                  std::accumulate(sorted.begin(), sorted.end(), 0.0));
        std::sort(samples.begin(), samples.end(),
                  [](const Sample& a, const Sample& b) { return a.milliseconds > b.milliseconds; });
        for (size_t i = 0; i < samples.size() && i < kSlowestLogged; ++i) {
            core::Log("perf: %s slow %s: id %d %.3f ms", phase, kKindNames[kind], samples[i].id,
                      samples[i].milliseconds);
        }
        samples.clear();
    }
}

bool InstallDrawCounter() {
    void* device = *reinterpret_cast<void**>(game::kD3DDevice);
    if (!device) {
        return false;
    }
    void** slots = *reinterpret_cast<void***>(device) + game::kDrawPrimitiveSlot;
    DWORD protection = 0;
    if (!VirtualProtect(slots, game::kDrawCallSlotCount * sizeof(void*), PAGE_READWRITE,
                        &protection)) {
        core::Log("perf: cannot patch the device vtable (error %lu)", GetLastError());
        return false;
    }
    g_drawPrimitive = reinterpret_cast<DrawPrimitiveFunction>(slots[0]);
    g_drawIndexed = reinterpret_cast<DrawIndexedFunction>(slots[1]);
    g_drawPrimitiveUp = reinterpret_cast<DrawPrimitiveUpFunction>(slots[2]);
    g_drawIndexedUp = reinterpret_cast<DrawIndexedUpFunction>(slots[3]);
    slots[0] = reinterpret_cast<void*>(&DrawPrimitiveHook);
    slots[1] = reinterpret_cast<void*>(&DrawIndexedHook);
    slots[2] = reinterpret_cast<void*>(&DrawPrimitiveUpHook);
    slots[3] = reinterpret_cast<void*>(&DrawIndexedUpHook);
    VirtualProtect(slots, game::kDrawCallSlotCount * sizeof(void*), protection, &protection);
    return true;
}

uint32_t TakeDrawCalls() {
    return std::exchange(g_drawCalls, 0u);
}

void FrameStats::Add(double milliseconds, uint32_t drawCalls) {
    milliseconds_.push_back(milliseconds);
    drawCalls_ += drawCalls;
}

void FrameStats::Log(const char* phase) {
    if (milliseconds_.empty()) {
        core::Log("perf: %s frames: none", phase);
        return;
    }
    std::vector<double> sorted = milliseconds_;
    std::sort(sorted.begin(), sorted.end());
    const double total = std::accumulate(sorted.begin(), sorted.end(), 0.0);
    const double mean = total / static_cast<double>(sorted.size());
    const auto over = [&sorted](double limit) {
        return static_cast<unsigned>(
            sorted.end() - std::upper_bound(sorted.begin(), sorted.end(), limit));
    };
    core::Log("perf: %s frames %u in %.1f s, mean %.3f ms (%.1f fps), median %.3f, p95 %.3f, "
              "p99 %.3f, max %.3f ms, over 16.7 ms %u, over 33.3 ms %u, draw calls %.1f per "
              "frame",
              phase, static_cast<unsigned>(sorted.size()), total / 1000.0, mean, 1000.0 / mean,
              Percentile(sorted, 0.5), Percentile(sorted, 0.95), Percentile(sorted, 0.99),
              sorted.back(), over(kFrame60), over(kFrame30),
              static_cast<double>(drawCalls_) / static_cast<double>(sorted.size()));
    milliseconds_.clear();
    drawCalls_ = 0;
}

}  // namespace autotest
