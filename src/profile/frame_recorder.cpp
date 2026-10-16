#include "profile/frame_recorder.h"

#include "core/log.h"
#include "core/module.h"
#include "game/profile_addresses.h"
#include "profile/device_counters.h"

#include <windows.h>
#include <psapi.h>

#include <cstdio>
#include <cstring>
#include <intrin.h>
#include <vector>

namespace profile {

FrameCounters g_frame = {};
bool g_recording = false;

namespace {

// Room for a run of 150 000 frames, reserved before the first one, so
// storing a frame never allocates.
constexpr size_t kReservedFrames = 150000;
// Process and texture memory are sampled every so many frames.
constexpr uint32_t kMemorySampleFrames = 30;
constexpr uint32_t kKilobyte = 1024;
constexpr uint32_t kMegabyte = 1024 * 1024;

enum class State { kOff, kArmed, kRecording, kStopping, kStopped };

struct FrameRecord {
    double startMs;
    double frameMs;
    FrameCounters counters;
    uint32_t streamingKb;
    uint32_t textureMb;
    uint32_t privateMb;
    float x, y, z;
};

constexpr const char* kStageNames[kStageCount] = {
    "idle_ms",      "process_ms", "streaming_ms", "sync_ms",     "audio_ms",
    "renderlist_ms", "prerender_ms", "mirrors_ms", "beginframe_ms", "scene_ms",
    "effects_ms",   "hud_ms",     "present_ms",   "instance_ms", "read_ms",
};
constexpr const char* kLoadNames[kLoadKindCount] = {"model", "txd", "col", "other"};

State g_state = State::kOff;
DWORD g_mainThread = 0;
double g_msPerTick = 0.0;
int64_t g_recordStart = 0;
int64_t g_frameStart = 0;
uint64_t g_cycleStart = 0;
int64_t g_tickEnd = 0;
uint64_t g_cycleEnd = 0;
std::vector<FrameRecord> g_frames;
uint32_t g_textureMb = 0;
uint32_t g_privateMb = 0;
float g_position[3] = {};

void SampleMemory() {
    PROCESS_MEMORY_COUNTERS_EX counters = {};
    counters.cb = sizeof(counters);
    if (GetProcessMemoryInfo(GetCurrentProcess(),
                             reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                             sizeof(counters))) {
        g_privateMb = static_cast<uint32_t>(counters.PrivateUsage / kMegabyte);
    }
    g_textureMb = AvailableTextureMemoryMb();
}

void StoreFrame(int64_t now) {
    if (g_frames.size() % kMemorySampleFrames == 0) {
        SampleMemory();
    }
    FrameRecord record = {};
    record.startMs = static_cast<double>(g_frameStart - g_recordStart) * g_msPerTick;
    record.frameMs = static_cast<double>(now - g_frameStart) * g_msPerTick;
    record.counters = g_frame;
    record.streamingKb =
        *reinterpret_cast<const uint32_t*>(game::kStreamingMemoryUsed) / kKilobyte;
    record.textureMb = g_textureMb;
    record.privateMb = g_privateMb;
    record.x = g_position[0];
    record.y = g_position[1];
    record.z = g_position[2];
    g_frames.push_back(record);
}

void StartFrame(int64_t now) {
    std::memset(&g_frame, 0, sizeof(g_frame));
    g_frame.slowestLoadId = -1;
    g_frameStart = now;
}

double Milliseconds(int64_t ticks) {
    return static_cast<double>(ticks) * g_msPerTick;
}

void WriteHeader(FILE* file) {
    std::fprintf(file, "frame,t_ms,frame_ms");
    for (const char* name : kStageNames) {
        std::fprintf(file, ",%s", name);
    }
    for (const char* name : kLoadNames) {
        std::fprintf(file, ",%s_ms,%s_n", name, name);
    }
    std::fprintf(file, ",slowest_id,slowest_ms,reads,instances,resentries,resentry_kb,atomics,"
                       "draws,primitives,draw_ms,entities,lods,streaming_kb,texture_free_mb,"
                       "private_mb,x,y,z,draw_errors,begin_errors,present_errors\n");
}

void WriteRow(FILE* file, size_t index, const FrameRecord& record, double msPerCycle) {
    const FrameCounters& counters = record.counters;
    std::fprintf(file, "%u,%.3f,%.4f", static_cast<unsigned>(index), record.startMs,
                 record.frameMs);
    for (const int64_t ticks : counters.stageTicks) {
        std::fprintf(file, ",%.4f", Milliseconds(ticks));
    }
    for (size_t kind = 0; kind < kLoadKindCount; ++kind) {
        std::fprintf(file, ",%.4f,%u", Milliseconds(counters.loadTicks[kind]),
                     counters.loads[kind]);
    }
    std::fprintf(file, ",%d,%.4f,%u,%u,%u,%u,%u,%u,%u,%.4f,%u,%u,%u,%u,%u,%.1f,%.1f,%.1f,"
                       "%u,%u,%u\n",
                 counters.slowestLoadId, Milliseconds(counters.slowestLoadTicks), counters.reads,
                 counters.instances, counters.resEntries, counters.resEntryBytes / kKilobyte,
                 counters.atomics, counters.draws, counters.primitives,
                 static_cast<double>(counters.drawCycles) * msPerCycle, counters.visibleEntities,
                 counters.visibleLods, record.streamingKb, record.textureMb, record.privateMb,
                 record.x, record.y, record.z, counters.drawErrors, counters.beginErrors,
                 counters.presentErrors);
}

void LogSummary(const char* name, double msPerCycle) {
    double total = 0.0;
    double stages[kStageCount] = {};
    double drawMs = 0.0;
    uint64_t draws = 0;
    for (const FrameRecord& record : g_frames) {
        total += record.frameMs;
        for (size_t stage = 0; stage < kStageCount; ++stage) {
            stages[stage] += Milliseconds(record.counters.stageTicks[stage]);
        }
        drawMs += static_cast<double>(record.counters.drawCycles) * msPerCycle;
        draws += record.counters.draws;
    }
    const double frames = static_cast<double>(g_frames.size());
    core::Log("profile: %s: %u frames in %.1f s, %.1f fps, mean frame %.3f ms, process %.3f, "
              "scene %.3f, present %.3f, %.0f draws (%.3f ms) per frame",
              name, static_cast<unsigned>(g_frames.size()), total / 1000.0,
              frames * 1000.0 / total, total / frames, stages[kProcessStage] / frames,
              stages[kSceneStage] / frames, stages[kPresentStage] / frames,
              static_cast<double>(draws) / frames, drawMs / frames);
}

}  // namespace

int64_t Ticks() {
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

bool OnMainThread() {
    return GetCurrentThreadId() == g_mainThread;
}

void BeginFrame(int64_t now) {
    switch (g_state) {
    case State::kArmed:
        g_recordStart = now;
        g_cycleStart = __rdtsc();
        g_state = State::kRecording;
        g_recording = true;
        core::SetMutedThread(GetCurrentThreadId());
        StartFrame(now);
        break;
    case State::kRecording:
        StoreFrame(now);
        StartFrame(now);
        break;
    case State::kStopping:
        StoreFrame(now);
        g_tickEnd = now;
        g_cycleEnd = __rdtsc();
        g_recording = false;
        g_state = State::kStopped;
        core::SetMutedThread(0);
        break;
    default:
        break;
    }
}

void StartRecording() {
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    g_msPerTick = 1000.0 / static_cast<double>(frequency.QuadPart);
    g_mainThread = GetCurrentThreadId();
    g_frames.clear();
    g_frames.reserve(kReservedFrames);
    SampleMemory();
    g_state = State::kArmed;
}

void StopRecording() {
    if (g_state == State::kRecording) {
        g_state = State::kStopping;
    }
}

bool RecordingStopped() {
    return g_state == State::kStopped;
}

void SetPosition(float x, float y, float z) {
    g_position[0] = x;
    g_position[1] = y;
    g_position[2] = z;
}

bool SaveRecording(const std::wstring& path, const char* name) {
    g_state = State::kOff;
    const double cycles = static_cast<double>(g_cycleEnd - g_cycleStart);
    const double msPerCycle = cycles > 0.0 ? Milliseconds(g_tickEnd - g_recordStart) / cycles
                                           : 0.0;
    if (g_frames.empty()) {
        core::Log("profile: %s: no frames", name);
        return false;
    }
    LogSummary(name, msPerCycle);
    core::Log("profile: %s: %u log lines of the main thread dropped while recording", name,
              core::TakeMutedLineCount());
    bool valid = true;
    for (size_t i = 0; i < g_frames.size(); ++i) {
        const FrameCounters& frame = g_frames[i].counters;
        if (frame.drawErrors || frame.beginErrors || frame.presentErrors) {
            core::Log("profile: %s: results rejected: frame %u render errors %u/%u/%u",
                      name, static_cast<unsigned>(i), frame.drawErrors, frame.beginErrors,
                      frame.presentErrors);
            valid = false;
            break;
        }
    }
    FILE* file = _wfopen(path.c_str(), L"wb");
    if (!file) {
        core::Log("profile: cannot write %s", core::Narrow(path).c_str());
        return false;
    }
    WriteHeader(file);
    for (size_t i = 0; i < g_frames.size(); ++i) {
        WriteRow(file, i, g_frames[i], msPerCycle);
    }
    const bool written = std::fclose(file) == 0;
    g_frames.clear();
    return written && valid;
}

}  // namespace profile
