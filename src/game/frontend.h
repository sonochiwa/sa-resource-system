#pragma once

#include <cstdint>

// Control of the game's start-up and main loop for the Debug autotest.
namespace game {

// Checks the code the functions below rely on; false leaves the game alone.
bool VerifyAutotestSites();

// Lets the menu finish changing the display mode before starting or loading.
bool LoadMenuReady();

// Called on every CPad::UpdatePads: jumps over the logo and intro movies and
// keeps the main menu from opening, so the frontend starts a new game.
void SkipToNewGame();

// gGameState, for the log.
int32_t GameState();

// Debug tests can request WM_CLOSE on their own device window; otherwise
// the main loop ends after the current frame.
void RequestQuit();

}  // namespace game
