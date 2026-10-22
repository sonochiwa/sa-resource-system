#include "autotest/audit_cutscenes.h"

#include "core/log.h"
#include "game/cutscene_addresses.h"
#include "game/render_test_addresses.h"

#include <cstddef>
#include <cstdint>
#include <iterator>

namespace autotest {
namespace {

constexpr const char* kCutscenes[] = {"intro1a", "sweet1a", "ryder1a", "cas_1a", "desert1"};
constexpr DWORD kPlaybackMs = 8000;
constexpr DWORD kLoadTimeoutMs = 60000;

using GameFunction = void(__cdecl*)();
using NameFunction = void(__cdecl*)(const char*);

enum class Phase { kLoading, kStarting, kPlaying };

size_t g_next = 0;
Phase g_phase = Phase::kLoading;
DWORD g_since = 0;
float g_playbackStart = 0.0f;

template <typename T>
const T& At(uintptr_t address) {
    return *reinterpret_cast<const T*>(address);
}

void Load(DWORD now) {
    core::Log("audit tour: cutscene %s loading", kCutscenes[g_next]);
    reinterpret_cast<NameFunction>(game::kLoadCutsceneData.address)(kCutscenes[g_next]);
    g_phase = Phase::kLoading;
    g_since = now;
}

}  // namespace

void StartAuditCutscenes(DWORD now) {
    g_next = 0;
    Load(now);
}

bool RunAuditCutscenes(DWORD now, bool& routeOk) {
    if (g_phase == Phase::kLoading) {
        if (At<int32_t>(game::kCutsceneLoadStatus) == game::kCutsceneLoaded) {
            reinterpret_cast<GameFunction>(game::kStartCutscene.address)();
            g_phase = Phase::kStarting;
            g_since = GetTickCount();
            return false;
        }
        if (now - g_since < kLoadTimeoutMs) {
            return false;
        }
        core::Log("audit tour: cutscene %s NOT LOADED", kCutscenes[g_next]);
        routeOk = false;
    } else if (g_phase == Phase::kStarting) {
        if (At<bool>(game::kCutsceneRunning)) {
            g_phase = Phase::kPlaying;
            g_since = now;
            g_playbackStart = At<float>(game::kCutsceneTimer);
            core::Log("audit tour: cutscene %s playing", kCutscenes[g_next]);
            return false;
        }
        if (now - g_since < kLoadTimeoutMs) {
            return false;
        }
        core::Log("audit tour: cutscene %s FAILED TO START", kCutscenes[g_next]);
        routeOk = false;
    } else {
        if (now - g_since < kPlaybackMs) {
            return false;
        }
        core::Log("audit tour: cutscene %s played after %lu ms native elapsed %.2f running %d",
                  kCutscenes[g_next], now - g_since,
                  At<float>(game::kCutsceneTimer) - g_playbackStart,
                  At<bool>(game::kCutsceneRunning) ? 1 : 0);
    }
    reinterpret_cast<GameFunction>(game::kDeleteCutsceneData.address)();
    if (++g_next >= std::size(kCutscenes)) {
        return true;
    }
    Load(now);
    return false;
}

}  // namespace autotest
