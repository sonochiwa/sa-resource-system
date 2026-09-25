#include "selftest/self_test.h"

#include "core/hook.h"
#include "core/log.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "selftest/clump_dump.h"

namespace selftest {
namespace {

using GameProcessFn = void(__cdecl*)();

GameProcessFn g_gameProcess = nullptr;
bool g_done = false;

// Runs at the start of a frame of the running game, where the streaming
// code may load synchronously as mission scripts do.
void RunOnce() {
    g_done = true;
    core::Log("self-test: loading model %d", kTestModelId);
    game::RequestModel(kTestModelId, game::kStreamingGameRequired);
    game::LoadAllRequestedModels(false);
    DumpVehicleModel(kTestModelId);
    game::SetModelIsDeletable(kTestModelId);
}

void __cdecl GameProcessHook() {
    if (!g_done) {
        RunOnce();
    }
    g_gameProcess();
}

}  // namespace

bool CreateSelfTestHook() {
    return core::CreateHook(game::kGameProcess, reinterpret_cast<void*>(&GameProcessHook),
                            reinterpret_cast<void**>(&g_gameProcess));
}

}  // namespace selftest
