#include "autotest/anim_test.h"

#include "anim/load_hook.h"
#include "autotest/anim_dump.h"
#include "autotest/watchdog.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/anim_addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/test_addresses.h"

#include <windows.h>

#include <cstdint>

namespace autotest {
namespace {

struct Vector {
    float x, y, z;
};

using FindPlayerCoorsFunction = Vector*(__cdecl*)(Vector*, int32_t);

// Frames of driven play after the blocks are tested; the pad pattern
// repeats every kCycle frames: walk, then sprint, with a jump in each half.
constexpr int32_t kSmokeFrames = 900;
constexpr int32_t kCycle = 240;
constexpr int32_t kSprintFrom = 120;
constexpr int32_t kJumpEvery = 60;
constexpr int32_t kJumpFrames = 4;
constexpr int32_t kLogEvery = 60;
constexpr int16_t kStickForward = -128;
constexpr int16_t kButtonDown = 255;

int32_t g_frame = -1;
bool g_canFindPlayer = false;

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

void LogPlayerPosition() {
    if (!g_canFindPlayer) {
        return;
    }
    Vector position = {};
    reinterpret_cast<FindPlayerCoorsFunction>(game::kFindPlayerCoors.address)(&position, -1);
    core::Log("autotest: frame %d player at %.2f %.2f %.2f", g_frame, position.x, position.y,
              position.z);
}

// Requests every registered block that is not loaded, one at a time, and
// releases it again; the load hook dumps each one.
void TestBlocks() {
    const int32_t count = At<int32_t>(game::kNumAnimBlocks);
    core::Log("autotest: %d animation blocks", count);
    for (int32_t index = 0; index < count; ++index) {
        const uintptr_t block = game::kAnimBlocks + index * game::kAnimBlockSize;
        const char* name = reinterpret_cast<const char*>(block);
        if (At<uint8_t>(block + game::kAnimBlockLoaded) != 0) {
            core::Log("autotest: block %s was already loaded", name);
            continue;
        }
        const DWORD start = GetTickCount();
        game::RequestModel(game::kIfpBase + index, game::kStreamingGameRequired);
        game::LoadAllRequestedModels(false);
        const bool loaded = At<uint8_t>(block + game::kAnimBlockLoaded) != 0;
        game::SetModelIsDeletable(game::kIfpBase + index);
        if (loaded && At<int16_t>(block + game::kAnimBlockReferences) == 0) {
            game::RemoveModel(game::kIfpBase + index);
        }
        core::Log("autotest: block %s %s in %lu ms", name, loaded ? "done" : "NOT LOADED",
                  GetTickCount() - start);
    }
}

}  // namespace

void StartAnimationTest() {
    anim::SetLoadObserver(&DumpAnimationBlock);
}

bool RunAnimationTestFrame() {
    ++g_frame;
    if (g_frame == 0) {
        StopWatchdog();
        g_canFindPlayer = core::VerifyPattern(game::kFindPlayerCoors);
        TestBlocks();
        core::Log("autotest: smoke test for %d frames", kSmokeFrames);
        LogPlayerPosition();
        return false;
    }
    if (g_frame % kLogEvery == 0) {
        LogPlayerPosition();
    }
    return g_frame >= kSmokeFrames;
}

void DriveAnimationTestPad() {
    if (g_frame < 0) {
        return;
    }
    const int32_t phase = g_frame % kCycle;
    const uintptr_t pad = game::kPlayerPad;
    At<int16_t>(pad + game::kPadLeftStickX) = 0;
    At<int16_t>(pad + game::kPadLeftStickY) = kStickForward;
    At<int16_t>(pad + game::kPadButtonCross) = phase >= kSprintFrom ? kButtonDown : 0;
    At<int16_t>(pad + game::kPadButtonSquare) = phase % kJumpEvery < kJumpFrames ? kButtonDown : 0;
}

}  // namespace autotest
