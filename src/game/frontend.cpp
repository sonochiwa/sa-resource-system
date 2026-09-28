#include "game/frontend.h"

#include "core/patch.h"
#include "game/addresses.h"
#include "game/debug_addresses.h"

#include <windows.h>

#include <cstdint>

namespace game {
namespace {

// Movies are skipped once they have played this long, as a player would;
// skipping on their first frame hung the game at start-up in some runs.
constexpr DWORD kMovieSkipDelayMs = 1000;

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
    return allMatch;
}

void SkipToNewGame() {
    int32_t& state = Global<int32_t>(kGameState);
    // The transitions WinMain makes when a key is pressed during a movie.
    if (state == kGameStatePlayingLogo || state == kGameStatePlayingIntro) {
        if (MoviePlayedLongEnough(state)) {
            state = state == kGameStatePlayingLogo ? kGameStateTitle : kGameStateFrontendLoading;
        }
    } else if (state == kGameStateFrontendIdle) {
        // FrontendIdle opens the menu right after this call when the flag is
        // set; with the menu closed, WinMain goes on to start a new game.
        Global<uint8_t>(kMenuActivateNextFrame) = 0;
        Global<uint8_t>(kMenuActive) = 0;
    }
}

int32_t GameState() {
    return Global<int32_t>(kGameState);
}

void RequestQuit() {
    Global<int32_t>(kRsGlobalQuit) = 1;
}

}  // namespace game
