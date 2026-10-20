#include "game/frontend.h"

#include "core/log.h"
#include "core/module.h"
#include "core/patch.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/debug_addresses.h"
#include "game/render_api.h"
#include "game/test_addresses.h"

#include <windows.h>
#include <d3d9.h>

#include <cstdint>

namespace game {
namespace {

// Movies are skipped once they have played this long, as a player would;
// skipping on their first frame hung the game at start-up in some runs.
constexpr DWORD kMovieSkipDelayMs = 1000;
constexpr DWORD kMenuSettleMs = 500;
bool g_newGameRequested = false;

template <typename T>
T& Global(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

bool MoviePlayedLongEnough(int32_t state) {
    static int32_t movie = -1;
    static DWORD since = 0;
    const DWORD now = GetTickCount();
    if (movie != state) {
        movie = state;
        since = now;
    }
    return now - since >= kMovieSkipDelayMs;
}

}  // namespace

bool VerifyAutotestSites() {
    bool allMatch = core::VerifySite(kUpdatePads) || core::IsForeignDetour(kUpdatePads);
    for (const core::CodeSite& site : kAutotestSites) {
        allMatch = core::VerifySite(site) && allMatch;
    }
    return core::VerifyPattern(kSwitchMenuScreen) && allMatch;
}

bool LoadMenuReady() {
    static DWORD readySince = 0;
    static HRESULT previous = E_UNEXPECTED;
    static int previousFocus = -1;
    DWORD owner = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &owner);
    const int focused = owner == GetCurrentProcessId() ? 1 : 0;
    if (focused != previousFocus) {
        core::Log("autotest: menu foreground %u", static_cast<unsigned>(focused));
        previousFocus = focused;
    }
    auto* device = static_cast<IDirect3DDevice9*>(Direct3DDevice());
    const HRESULT status = device ? device->TestCooperativeLevel() : D3DERR_DEVICELOST;
    if (status != previous) {
        core::Log("autotest: menu device status 0x%08X", static_cast<unsigned>(status));
        previous = status;
    }
    if (!focused || !Global<uint8_t>(kMenuActive) || status != D3D_OK) {
        readySince = 0;
        return false;
    }
    const DWORD now = GetTickCount();
    if (!readySince) {
        readySince = now;
    }
    return now - readySince >= kMenuSettleMs;
}

void SkipToNewGame() {
    int32_t& state = Global<int32_t>(kGameState);
    // The transitions WinMain makes when a key is pressed during a movie.
    if (state == kGameStatePlayingLogo || state == kGameStatePlayingIntro) {
        if (MoviePlayedLongEnough(state)) {
            state = state == kGameStatePlayingLogo ? kGameStateTitle : kGameStateFrontendLoading;
        }
    } else if (state == kGameStateFrontendIdle && !g_newGameRequested && LoadMenuReady()) {
        // The native menu applies the new-game loading and timer state. Just
        // hiding it leaves its user-pause flag set after initialisation.
        using MenuScreenFunction = void(__thiscall*)(void*, int8_t);
        g_newGameRequested = true;
        reinterpret_cast<MenuScreenFunction>(kSwitchMenuScreen.address)(
            reinterpret_cast<void*>(kFrontEndMenuManager), kMenuNewGameAsk);
        core::Log("autotest: starting new game through frontend");
    }
}

int32_t GameState() {
    return Global<int32_t>(kGameState);
}

void RequestQuit() {
    if constexpr (core::kDebugBuild) {
        if (core::EnvironmentFlag(L"RESOURCESYSTEM_AUTOTEST_WINDOW_CLOSE")) {
            auto* device = static_cast<IDirect3DDevice9*>(Direct3DDevice());
            D3DDEVICE_CREATION_PARAMETERS creation = {};
            const HRESULT status = device ? device->GetCreationParameters(&creation)
                                          : D3DERR_INVALIDCALL;
            DWORD error = ERROR_SUCCESS;
            if (SUCCEEDED(status)) {
                DWORD owner = 0;
                if (!GetWindowThreadProcessId(creation.hFocusWindow, &owner)) {
                    error = GetLastError();
                } else if (owner != GetCurrentProcessId()) {
                    error = ERROR_INVALID_OWNER;
                } else if (PostMessageW(creation.hFocusWindow, WM_CLOSE, 0, 0)) {
                    wchar_t windowClass[96] = {};
                    if (GetClassNameW(creation.hFocusWindow, windowClass, 96)) {
                        core::Log("autotest: close target %p class %ls",
                                  creation.hFocusWindow, windowClass);
                    } else {
                        core::Log("autotest: close target class unavailable (error %lu)",
                                  GetLastError());
                    }
                    core::Log("autotest: WM_CLOSE requested");
                    return;
                } else {
                    error = GetLastError();
                }
            }
            core::Log("autotest: WM_CLOSE unavailable (device 0x%08X, error %lu); "
                      "requesting main-loop exit", static_cast<unsigned>(status), error);
        }
    }
    Global<int32_t>(kRsGlobalQuit) = 1;
}

}  // namespace game
