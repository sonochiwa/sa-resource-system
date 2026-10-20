#pragma once

namespace autotest {

// Service a bounded number of messages between complete model operations.
// False after WM_QUIT; the message remains available to the outer game loop.
bool ProcessTestMessages();

// A dispatched window callback must not recursively advance the test/game.
bool TestMessageDispatchActive();
bool TestQuitRequested();

}
