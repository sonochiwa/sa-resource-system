#include "autotest/test_messages.h"

#include <windows.h>

namespace autotest {
namespace {

bool g_dispatching = false;
bool g_quit = false;
constexpr int kMaximumMessages = 64;

}

bool ProcessTestMessages() {
    if (g_quit || g_dispatching) {
        return !g_quit;
    }
    g_dispatching = true;
    MSG message = {};
    for (int count = 0; count < kMaximumMessages; ++count) {
        if (!PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            break;
        }
        if (message.message == WM_QUIT) {
            g_quit = true;
            PostQuitMessage(static_cast<int>(message.wParam));
            break;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    g_dispatching = false;
    return !g_quit;
}

bool TestMessageDispatchActive() {
    return g_dispatching;
}

bool TestQuitRequested() {
    return g_quit;
}

}
