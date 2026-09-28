#include "cook/background_cook.h"

#include "cook/cook_store.h"
#include "core/log.h"

#include <windows.h>

#include <atomic>
#include <cfloat>

namespace cook {
namespace {

// A progress line after every so many resources, since a session may end
// before the cooker does.
constexpr size_t kProgressStep = 2000;

std::atomic<bool> g_started = false;
Builder g_builder = nullptr;
// The main thread's x87 and SSE control words: Direct3D lowers the x87
// precision there, and the cooked files must hold what the main thread would
// build.
unsigned int g_x87 = 0;
unsigned int g_sse = 0;

DWORD WINAPI CookAll(LPVOID) {
    // Background mode lowers the thread's disk and memory priority too, so the
    // reads of the streaming thread go first.
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
    unsigned int x87 = 0;
    unsigned int sse = 0;
    __control87_2(g_x87, _MCW_PC | _MCW_RC, &x87, nullptr);
    __control87_2(g_sse, _MCW_RC | _MCW_DN, nullptr, &sse);
    const DWORD start = GetTickCount();
    const std::vector<std::pair<int32_t, Target>> targets = TargetsWithoutFile();
    size_t cooked = 0;
    size_t done = 0;
    for (const auto& [streamingId, target] : targets) {
        // The loaders cook what the game streams meanwhile.
        CookedFile existing;
        std::vector<uint8_t> file = Find(target.name, target.stamp, existing)
                                        ? std::vector<uint8_t>()
                                        : g_builder(streamingId);
        if (!file.empty() && SaveTarget(streamingId, std::move(file), &target)) {
            ++cooked;
        }
        if (++done % kProgressStep == 0) {
            core::Log("cook: %u of %u resources done in the background, %lu ms",
                      static_cast<unsigned>(done), static_cast<unsigned>(targets.size()),
                      GetTickCount() - start);
        }
    }
    core::Log("cook: %u of %u resources cooked in the background in %lu ms",
              static_cast<unsigned>(cooked), static_cast<unsigned>(targets.size()),
              GetTickCount() - start);
    return 0;
}

}  // namespace

void StartBackgroundCooking(Builder builder) {
    if (g_started.exchange(true)) {
        return;
    }
    g_builder = builder;
    __control87_2(0, 0, &g_x87, &g_sse);
    const HANDLE thread = CreateThread(nullptr, 0, CookAll, nullptr, CREATE_SUSPENDED, nullptr);
    if (!thread) {
        core::Log("cook: no background thread (error %lu)", GetLastError());
        return;
    }
    ResumeThread(thread);
    CloseHandle(thread);
}

}  // namespace cook
