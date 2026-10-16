#include "autotest/save_start.h"

#include "autotest/content_scene.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/debug_addresses.h"
#include "game/frontend.h"
#include "game/test_addresses.h"

#include <windows.h>

#include <initializer_list>

namespace autotest {
namespace {

int32_t g_slot = -1;
bool g_requested = false;
bool g_ready = false;

using MenuScreenFunction = void(__thiscall*)(void*, int8_t);

}

bool PrepareSaveStart() {
    wchar_t value[4] = {};
    const DWORD size = GetEnvironmentVariableW(L"RESOURCESYSTEM_AUTOTEST_SEED_SLOT", value, 4);
    if (size == 0) {
        return true;
    }
    if (size != 1 || value[0] < L'1' || value[0] > L'8') {
        core::Log("autotest: seed slot must be 1-8; test not started");
        return false;
    }
    for (const core::PatternSite* site :
         {&game::kCheckSlotDataValid, &game::kSwitchMenuScreen}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    g_slot = value[0] - L'1';
    return PrepareContentScene();
}

bool DriveSaveStart(void (__cdecl* updatePads)()) {
    if (g_slot < 0 || game::GameState() != game::kGameStateFrontendIdle) {
        return false;
    }
    // The frontend must run once before its load flags can be set.
    updatePads();
    if (g_requested) {
        if (*reinterpret_cast<int8_t*>(game::kMenuCurrentScreen) == game::kMenuLoadError) {
            core::Log("autotest: seed slot %d is invalid; test aborted", g_slot + 1);
            game::RequestQuit();
        }
        return true;
    }
    if (!game::LoadMenuReady()) {
        return true;
    }
    g_requested = true;
    *reinterpret_cast<uint8_t*>(game::kMenuSelectedSave) = static_cast<uint8_t>(g_slot);
    // Let ProcessFileActions apply the native main-menu loading rules;
    // checking a slot here would delete RW objects during pad processing.
    reinterpret_cast<MenuScreenFunction>(game::kSwitchMenuScreen.address)(
        reinterpret_cast<void*>(game::kFrontEndMenuManager), game::kMenuLoadFirstSave);
    core::Log("autotest: loading seed slot %d through frontend", g_slot + 1);
    return true;
}

bool SaveStartReady() {
    if (g_slot < 0 || g_ready) {
        return true;
    }
    // A loaded game still has queued scene, camera and streaming work.
    // Starting another cutscene before it settles can overlap its camera.
    g_ready = ContentSceneReady();
    if (g_ready) {
        core::Log("autotest: seed slot scene ready");
    }
    return g_ready;
}

}
