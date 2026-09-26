#include "game/frontend.h"

#include "core/patch.h"
#include "game/addresses.h"

#include <cstdint>

namespace game {
namespace {

template <typename T>
T& Global(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

}  // namespace

bool VerifyAutotestSites() {
    bool allMatch = core::VerifySite(kUpdatePads);
    for (const core::CodeSite& site : kAutotestSites) {
        allMatch = core::VerifySite(site) && allMatch;
    }
    return allMatch;
}

void SkipToNewGame() {
    int32_t& state = Global<int32_t>(kGameState);
    if (state >= kGameStateMoviesFirst && state <= kGameStateMoviesLast) {
        state = kGameStateFrontendLoading;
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
