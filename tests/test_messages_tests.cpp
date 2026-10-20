#include "test_messages_tests.h"

#include "autotest/test_messages.h"
#include "test_support.h"

#include <windows.h>

namespace tests {
namespace {

constexpr UINT kWorkMessage = WM_APP + 19;
int g_received = 0;
bool g_dispatchSeen = false;
bool g_recursiveDispatch = false;

LRESULT CALLBACK TestWindow(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == kWorkMessage) {
        ++g_received;
        g_dispatchSeen = g_dispatchSeen || autotest::TestMessageDispatchActive();
        if (g_received == 1) {
            autotest::ProcessTestMessages();
            g_recursiveDispatch = g_received != 1;
        }
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}

void RunTestMessageTests() {
    const wchar_t* name = L"ResourceSystemTests.Messages";
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW type = {};
    type.hInstance = instance;
    type.lpfnWndProc = &TestWindow;
    type.lpszClassName = name;
    Check(RegisterClassW(&type) != 0, "test message class registered");
    const HWND window = CreateWindowExW(0, name, L"", 0, 0, 0, 0, 0,
                                         HWND_MESSAGE, nullptr, instance, nullptr);
    Check(window != nullptr, "owned message-only window created");
    if (!window) {
        UnregisterClassW(name, instance);
        return;
    }
    for (int i = 0; i < 100; ++i) {
        Check(PostMessageW(window, kWorkMessage, 0, 0) != FALSE, "test work message posted");
    }
    Check(autotest::ProcessTestMessages(), "work messages do not cancel test");
    Check(g_received > 0 && g_received < 100, "message service yields with work remaining");
    for (int attempt = 0; attempt < 100 && g_received < 100; ++attempt) {
        Check(autotest::ProcessTestMessages(), "remaining work continues");
    }
    Check(g_received == 100, "all owned work dispatched exactly once");
    Check(g_dispatchSeen && !g_recursiveDispatch, "window callback cannot recurse dispatch");
    Check(!autotest::TestMessageDispatchActive(), "dispatch guard released at boundary");
    PostQuitMessage(73);
    Check(!autotest::ProcessTestMessages(), "quit cancels diagnostic sweep");
    Check(autotest::TestQuitRequested(), "quit remains visible to caller");
    MSG quit = {};
    Check(PeekMessageW(&quit, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE) != FALSE &&
              quit.wParam == 73, "original quit code preserved for outer loop");
    Check(!autotest::ProcessTestMessages(), "cancelled sweep cannot resume work");
    DestroyWindow(window);
    UnregisterClassW(name, instance);
}

}
