#include "profile/stage_hooks.h"

#include "core/hook.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/loader_addresses.h"
#include "game/profile_addresses.h"
#include "game/render_test_addresses.h"
#include "game/rw_types.h"
#include "profile/frame_recorder.h"
#include "streaming/convert_hook.h"
#include "vfs/stream_reader.h"

#include <cstdint>
#include <vector>

namespace profile {
namespace {

using GameFunction = void(__cdecl*)();
using IdleFunction = void(__cdecl*)(void*);
using ShowRasterFunction = void*(__cdecl*)(void*);
using StreamSyncFunction = int32_t(__cdecl*)(int32_t);
using AtomicRenderFunction = game::RpAtomic*(__cdecl*)(game::RpAtomic*);
using AllocateResEntryFunction = void*(__cdecl*)(void*, void*, int32_t, void*);
using StartOfFrameFunction = bool(__cdecl*)(int16_t, int16_t, int16_t, int16_t, int16_t,
                                            int16_t, int16_t);
using AudioServiceFunction = void(__thiscall*)(void*);

IdleFunction g_idle = nullptr;
GameFunction g_gameProcess = nullptr;
GameFunction g_constructRenderList = nullptr;
ShowRasterFunction g_showRaster = nullptr;
StreamSyncFunction g_streamSync = nullptr;
AtomicRenderFunction g_atomicRender = nullptr;
AllocateResEntryFunction g_allocateResEntry = nullptr;
StartOfFrameFunction g_startOfFrame = nullptr;
AudioServiceFunction g_audioService = nullptr;

// A stage that is a void function of the main loop. A call nested in one of
// the same stage (RenderScene for a mirror) counts once.
template <Stage kStage>
struct TimedStage {
    static inline GameFunction original = nullptr;
    static inline int depth = 0;

    static void __cdecl Detour() {
        if (!Recording() || depth != 0) {
            original();
            return;
        }
        ++depth;
        const int64_t start = Ticks();
        original();
        g_frame.stageTicks[kStage] += Ticks() - start;
        --depth;
    }
};

void __cdecl IdleHook(void* parameter) {
    const int64_t start = Ticks();
    BeginFrame(start);
    g_idle(parameter);
    if (Recording()) {
        g_frame.stageTicks[kIdleStage] += Ticks() - start;
    }
}

void __cdecl GameProcessHook() {
    if (!Recording()) {
        g_gameProcess();
        return;
    }
    const int64_t start = Ticks();
    g_gameProcess();
    g_frame.stageTicks[kProcessStage] += Ticks() - start;
}

void __cdecl ConstructRenderListHook() {
    if (!Recording()) {
        g_constructRenderList();
        return;
    }
    const int64_t start = Ticks();
    g_constructRenderList();
    g_frame.stageTicks[kRenderListStage] += Ticks() - start;
    g_frame.visibleEntities = *reinterpret_cast<const uint32_t*>(game::kVisibleEntities);
    g_frame.visibleLods = *reinterpret_cast<const uint32_t*>(game::kVisibleLods);
}

bool __cdecl StartOfFrameHook(int16_t topRed, int16_t topGreen, int16_t topBlue,
                              int16_t bottomRed, int16_t bottomGreen, int16_t bottomBlue,
                              int16_t alpha) {
    if (!Recording()) {
        return g_startOfFrame(topRed, topGreen, topBlue, bottomRed, bottomGreen, bottomBlue,
                              alpha);
    }
    const int64_t start = Ticks();
    const bool started =
        g_startOfFrame(topRed, topGreen, topBlue, bottomRed, bottomGreen, bottomBlue, alpha);
    g_frame.stageTicks[kBeginFrameStage] += Ticks() - start;
    if (!started) {
        ++g_frame.beginErrors;
    }
    return started;
}

// A __thiscall member detoured as __fastcall: the object arrives in ecx,
// edx is unused.
void __fastcall AudioServiceHook(void* engine, void*) {
    if (!Recording()) {
        g_audioService(engine);
        return;
    }
    const int64_t start = Ticks();
    g_audioService(engine);
    g_frame.stageTicks[kAudioStage] += Ticks() - start;
}

void* __cdecl ShowRasterHook(void* camera) {
    if (!Recording()) {
        return g_showRaster(camera);
    }
    const int64_t start = Ticks();
    void* result = g_showRaster(camera);
    g_frame.stageTicks[kPresentStage] += Ticks() - start;
    if (!result) {
        ++g_frame.presentErrors;
    }
    return result;
}

int32_t __cdecl StreamSyncHook(int32_t channel) {
    if (!Recording() || !OnMainThread()) {
        return g_streamSync(channel);
    }
    const int64_t start = Ticks();
    const int32_t status = g_streamSync(channel);
    g_frame.stageTicks[kSyncStage] += Ticks() - start;
    return status;
}

// An atomic whose geometry has no instance data yet, or was changed since
// it was instanced, is instanced by its pipeline before it is drawn; the
// draw itself is a small part of that render. Geometry with morph targets
// keeps its instance data on the atomic.
bool WillInstance(const game::RpAtomic* atomic) {
    const game::RpGeometry* geometry = atomic->geometry;
    if (!geometry) {
        return false;
    }
    const void* entry = geometry->numMorphTargets != 1 ? atomic->repEntry : geometry->repEntry;
    return !entry || geometry->lockedSinceLastInst != 0;
}

game::RpAtomic* __cdecl AtomicRenderHook(game::RpAtomic* atomic) {
    if (!Recording() || !OnMainThread()) {
        return g_atomicRender(atomic);
    }
    ++g_frame.atomics;
    if (!WillInstance(atomic)) {
        return g_atomicRender(atomic);
    }
    const int64_t start = Ticks();
    game::RpAtomic* result = g_atomicRender(atomic);
    g_frame.stageTicks[kInstanceStage] += Ticks() - start;
    ++g_frame.instances;
    return result;
}

void* __cdecl AllocateResEntryHook(void* owner, void* ownerRef, int32_t size, void* notify) {
    if (Recording() && OnMainThread()) {
        ++g_frame.resEntries;
        g_frame.resEntryBytes += static_cast<uint32_t>(size);
    }
    return g_allocateResEntry(owner, ownerRef, size, notify);
}

LoadKind KindOf(int32_t streamingId) {
    if (streamingId < game::kTxdBase) {
        return kModelLoad;
    }
    if (streamingId < game::kColBase) {
        return kTxdLoad;
    }
    return streamingId < game::kIplBase ? kColLoad : kOtherLoad;
}

void __cdecl OnConvert(int32_t streamingId, int64_t ticks) {
    if (!Recording()) {
        return;
    }
    const LoadKind kind = KindOf(streamingId);
    g_frame.loadTicks[kind] += ticks;
    ++g_frame.loads[kind];
    if (ticks > g_frame.slowestLoadTicks) {
        g_frame.slowestLoadTicks = ticks;
        g_frame.slowestLoadId = streamingId;
    }
}

void __cdecl OnRead(int64_t ticks) {
    if (Recording()) {
        g_frame.stageTicks[kReadStage] += ticks;
        ++g_frame.reads;
    }
}

struct StageHook {
    const core::PatternSite* site;
    void* detour;
    void** original;
};

template <Stage kStage>
StageHook Timed(const core::PatternSite& site) {
    return {&site, reinterpret_cast<void*>(&TimedStage<kStage>::Detour),
            reinterpret_cast<void**>(&TimedStage<kStage>::original)};
}

template <typename Function>
StageHook Hook(const core::PatternSite& site, Function detour, Function* original) {
    return {&site, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original)};
}

}  // namespace

bool CreateStageHooks() {
    const StageHook hooks[] = {
        Hook(game::kIdle, &IdleHook, &g_idle),
        Hook(game::kConstructRenderList, &ConstructRenderListHook, &g_constructRenderList),
        Timed<kPreRenderStage>(game::kPreRender),
        Timed<kMirrorsStage>(game::kMirrorsBeforeRender),
        Hook(game::kStartOfFrame, &StartOfFrameHook, &g_startOfFrame),
        {&game::kAudioService, reinterpret_cast<void*>(&AudioServiceHook),
         reinterpret_cast<void**>(&g_audioService)},
        Timed<kSceneStage>(game::kRenderScene),
        Timed<kEffectsStage>(game::kRenderEffects),
        Timed<kHudStage>(game::kRender2dStuff),
        Timed<kStreamingStage>(game::kStreamingUpdate),
        Hook(game::kShowRaster, &ShowRasterHook, &g_showRaster),
        Hook(game::kCdStreamSync, &StreamSyncHook, &g_streamSync),
        Hook(game::kAtomicDefaultRender, &AtomicRenderHook, &g_atomicRender),
        Hook(game::kAllocateResEntry, &AllocateResEntryHook, &g_allocateResEntry),
    };
    std::vector<const core::PatternSite*> created;
    bool ok = true;
    for (const StageHook& hook : hooks) {
        if (!core::CreatePatternHook(*hook.site, hook.detour, hook.original)) {
            ok = false;
            break;
        }
        created.push_back(hook.site);
    }
    const bool process =
        ok && core::CreateHook(game::kGameProcess, reinterpret_cast<void*>(&GameProcessHook),
                               reinterpret_cast<void**>(&g_gameProcess), true);
    if (!process || !streaming::CreateConvertHook()) {
        if (process) {
            core::RemoveHook(game::kGameProcess);
        }
        for (const core::PatternSite* site : created) {
            core::RemovePatternHook(*site);
        }
        return false;
    }
    streaming::SetConvertObserver(&OnConvert);
    vfs::SetReadObserver(&OnRead);
    return true;
}

}  // namespace profile
