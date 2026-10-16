#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// The per-frame record of the profiler: what the hooks of stage_hooks.h and
// device_counters.h add up during a frame, kept in memory while recording
// and written as one CSV row per frame afterwards.
namespace profile {

// Main-thread stages, timed from entry to exit of the game function: Idle
// (the frame bar the main loop around it), CGame::Process (the world
// update), CStreaming::Update inside it, CdStreamSync (waits for the CdStream
// thread), CAudioEngine::Service, CRenderer::ConstructRenderList and
// PreRender, CMirrors::BeforeMainRender, DoRWStuffStartOfFrame_Horizon
// (camera clear and BeginScene), RenderScene, RenderEffects, Render2dStuff
// (HUD and 2D), RsCameraShowRaster (Present, with any wait for the GPU),
// atomic renders that instance their geometry first, and the main-thread
// part of reads of the virtual image.
enum Stage : size_t {
    kIdleStage,
    kProcessStage,
    kStreamingStage,
    kSyncStage,
    kAudioStage,
    kRenderListStage,
    kPreRenderStage,
    kMirrorsStage,
    kBeginFrameStage,
    kSceneStage,
    kEffectsStage,
    kHudStage,
    kPresentStage,
    kInstanceStage,
    kReadStage,
    kStageCount,
};

// Streamed resources converted (CStreaming::ConvertBufferToObject), by kind.
enum LoadKind : size_t { kModelLoad, kTxdLoad, kColLoad, kOtherLoad, kLoadKindCount };

struct FrameCounters {
    int64_t stageTicks[kStageCount];
    int64_t loadTicks[kLoadKindCount];
    uint32_t loads[kLoadKindCount];
    int32_t slowestLoadId;
    int64_t slowestLoadTicks;
    uint32_t reads;
    uint32_t instances;
    uint32_t resEntries;
    uint32_t resEntryBytes;
    uint32_t atomics;
    uint32_t draws;
    uint32_t drawErrors;
    uint32_t beginErrors;
    uint32_t presentErrors;
    uint32_t primitives;
    uint64_t drawCycles;
    uint32_t visibleEntities;
    uint32_t visibleLods;
};

// The frame being recorded. Hooks add to it only while Recording() and on
// the main thread.
extern FrameCounters g_frame;
extern bool g_recording;

inline bool Recording() { return g_recording; }

// QueryPerformanceCounter.
int64_t Ticks();
bool OnMainThread();

// Called by the Idle hook at the start of every frame: ends the frame before
// and starts the next while recording.
void BeginFrame(int64_t now);

// The recording starts with the next frame and ends at the frame boundary
// after StopRecording; RecordingStopped() then tells that the last frame is
// stored.
void StartRecording();
void StopRecording();
bool RecordingStopped();

// The scenario's camera position, stored with each frame.
void SetPosition(float x, float y, float z);

// Logs frame count, rate and mean stage times of the stored frames under the
// name, writes them as CSV and forgets them. Rendering errors reject the
// results but keep the diagnostic CSV; false also for an unwritable output.
bool SaveRecording(const std::wstring& path, const char* name);

}  // namespace profile
