#include "autotest/watchdog.h"

#include "core/log.h"
#include "core/patch.h"
#include "core/thread_freeze.h"
#include "game/frontend.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>

namespace autotest {
namespace {

constexpr DWORD kPollMs = 1000;
constexpr DWORD kStuckMs = 30000;
constexpr int kMaxReports = 2;
constexpr size_t kStackWords = 1024;
constexpr DWORD kExecutableProtect =
    PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;

std::atomic<DWORD> g_mainThread{0};
std::atomic<bool> g_stopped{false};

// "0x00123456 module.dll+0x3456" for an address in executable module code.
std::string CodeAddress(uintptr_t address) {
    MEMORY_BASIC_INFORMATION info = {};
    if (VirtualQuery(reinterpret_cast<const void*>(address), &info, sizeof(info)) !=
            sizeof(info) ||
        info.State != MEM_COMMIT || (info.Protect & kExecutableProtect) == 0) {
        return {};
    }
    HMODULE module = nullptr;
    wchar_t path[MAX_PATH] = {};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(address), &module) ||
        !GetModuleFileNameW(module, path, MAX_PATH)) {
        return {};
    }
    const wchar_t* name = std::wcsrchr(path, L'\\');
    char text[MAX_PATH + 32];
    std::snprintf(text, sizeof(text), "0x%08X %ls+0x%X", static_cast<unsigned>(address),
                  name ? name + 1 : path,
                  static_cast<unsigned>(address - reinterpret_cast<uintptr_t>(module)));
    return text;
}

// The thread is suspended only while its registers and stack are copied: the
// log takes locks the thread may hold.
void LogMainThread(DWORD threadId) {
    const HANDLE thread =
        OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, threadId);
    if (!thread) {
        core::Log("autotest: watchdog cannot open the main thread (%lu)", GetLastError());
        return;
    }
    CONTEXT context = {};
    context.ContextFlags = CONTEXT_CONTROL;
    static uintptr_t stack[kStackWords];
    size_t words = 0;
    bool locked = false;
    DWORD lockError = ERROR_SUCCESS;
    {
        const core::ThreadFreezeLock freeze(0);
        locked = freeze.Held();
        lockError = freeze.Error();
        if (locked && SuspendThread(thread) != static_cast<DWORD>(-1)) {
            if (GetThreadContext(thread, &context)) {
                const auto* top = reinterpret_cast<const uintptr_t*>(context.Esp);
                while (words < kStackWords &&
                       core::IsReadable(reinterpret_cast<uintptr_t>(top + words),
                                        sizeof(uintptr_t))) {
                    stack[words] = top[words];
                    ++words;
                }
            }
            ResumeThread(thread);
        }
    }
    CloseHandle(thread);
    if (!locked) {
        core::Log("autotest: watchdog skipped thread snapshot; freeze lock unavailable (%lu)",
                  lockError);
        return;
    }
    core::Log("autotest: game state %d unchanged for %lu s; main thread at %s",
              game::GameState(), kStuckMs / 1000, CodeAddress(context.Eip).c_str());
    for (size_t i = 0; i < words; ++i) {
        const std::string code = CodeAddress(stack[i]);
        if (!code.empty()) {
            core::Log("autotest:   stack %s", code.c_str());
        }
    }
}

DWORD WINAPI Watch(LPVOID) {
    int32_t state = game::GameState();
    DWORD since = GetTickCount();
    int reports = 0;
    while (!g_stopped && reports < kMaxReports) {
        Sleep(kPollMs);
        const int32_t now = game::GameState();
        if (now != state) {
            state = now;
            since = GetTickCount();
        } else if (GetTickCount() - since >= kStuckMs && g_mainThread != 0 && !g_stopped) {
            LogMainThread(g_mainThread);
            since = GetTickCount();
            ++reports;
        }
    }
    return 0;
}

}  // namespace

void StartWatchdog() {
    const HANDLE thread = CreateThread(nullptr, 0, Watch, nullptr, 0, nullptr);
    if (!thread) {
        core::Log("autotest: watchdog thread not started (%lu)", GetLastError());
        return;
    }
    CloseHandle(thread);
}

void SetMainThread(uint32_t threadId) {
    g_mainThread = threadId;
}

void StopWatchdog() {
    g_stopped = true;
}

}  // namespace autotest
