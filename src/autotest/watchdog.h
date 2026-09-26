#pragma once

#include <cstdint>

namespace autotest {

// Starts a thread that, while the game state stays the same for a long time
// before the autotest runs, logs where the game's main thread is: its
// instruction pointer and the code addresses on its stack, with their modules.
void StartWatchdog();

// The game's main thread, recorded from a hook it runs.
void SetMainThread(uint32_t threadId);

// Ends the watch; called when the autotest starts.
void StopWatchdog();

}  // namespace autotest
