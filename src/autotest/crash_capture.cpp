#include "autotest/crash_capture.h"

#include "core/log.h"

#include <windows.h>

#include <cstdint>
#include <cwchar>
#include <initializer_list>
#include <string>

namespace autotest {
namespace {

// Fixed x86 IPC layout, independently checked by the private external dumper.
struct CaptureState {
    uint32_t magic;
    uint32_t version;
    uint32_t pid;
    volatile LONG observerReady;
    uint64_t created;
    uint32_t exceptionPointers;
    uint32_t threadId;
    uint32_t code;
    volatile LONG captured;
};
static_assert(sizeof(CaptureState) == 40);

HANDLE g_mapping = nullptr;
HANDLE g_ready = nullptr;
HANDLE g_done = nullptr;
CaptureState* g_state = nullptr;
EXCEPTION_RECORD g_record = {};
CONTEXT g_context = {};
EXCEPTION_POINTERS g_pointers = {&g_record, &g_context};
PVOID g_handler = nullptr;

void CloseCapture() {
    if (g_state) {
        UnmapViewOfFile(g_state);
        g_state = nullptr;
    }
    for (HANDLE* handle : {&g_ready, &g_done, &g_mapping}) {
        if (*handle) {
            CloseHandle(*handle);
            *handle = nullptr;
        }
    }
}

LONG CALLBACK CaptureFault(EXCEPTION_POINTERS* pointers) {
    if (!pointers || !pointers->ExceptionRecord || !pointers->ContextRecord || !g_state ||
        pointers->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION ||
        InterlockedCompareExchange(&g_state->observerReady, 0, 0) != 1 ||
        InterlockedCompareExchange(&g_state->captured, 1, 0) != 0) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    // No allocation, file I/O or logging lock on the faulting thread.
    g_record = *pointers->ExceptionRecord;
    g_context = *pointers->ContextRecord;
    g_state->threadId = GetCurrentThreadId();
    g_state->code = g_record.ExceptionCode;
    MemoryBarrier();
    if (SetEvent(g_ready)) {
        WaitForSingleObject(g_done, 60000);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

bool CreateCaptureObjects() {
    FILETIME created = {}, exited = {}, kernel = {}, user = {};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        return false;
    }
    const uint64_t stamp = (static_cast<uint64_t>(created.dwHighDateTime) << 32) |
                           created.dwLowDateTime;
    wchar_t name[128] = {};
    swprintf_s(name, L"Local\\ResourceSystemCrash-%lu-%llu", GetCurrentProcessId(), stamp);
    g_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                   sizeof(CaptureState), name);
    if (!g_mapping || GetLastError() == ERROR_ALREADY_EXISTS) {
        return false;
    }
    g_state = static_cast<CaptureState*>(MapViewOfFile(g_mapping, FILE_MAP_ALL_ACCESS,
                                                       0, 0, sizeof(CaptureState)));
    const std::wstring base = name;
    g_ready = CreateEventW(nullptr, FALSE, FALSE, (base + L"-ready").c_str());
    if (!g_ready || GetLastError() == ERROR_ALREADY_EXISTS) {
        return false;
    }
    g_done = CreateEventW(nullptr, FALSE, FALSE, (base + L"-done").c_str());
    if (!g_state || !g_done || GetLastError() == ERROR_ALREADY_EXISTS) {
        return false;
    }
    g_state->version = 1;
    g_state->pid = GetCurrentProcessId();
    g_state->created = stamp;
    g_state->exceptionPointers = reinterpret_cast<uint32_t>(&g_pointers);
    MemoryBarrier();
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&g_state->magic), 0x52534343);
    return true;
}

}

bool PrepareCrashCapture() {
    if constexpr (core::kDebugBuild) {
        wchar_t flag[4] = {};
        const DWORD size = GetEnvironmentVariableW(
            L"RESOURCESYSTEM_DEBUG_CRASH_CAPTURE", flag, 4);
        if (size == 0 || g_handler) {
            return true;
        }
        if (size != 1 || flag[0] != L'1') {
            core::Log("crash capture: explicit flag 1 required");
            return false;
        }
        if (CreateCaptureObjects()) {
            g_handler = AddVectoredExceptionHandler(1, &CaptureFault);
        }
        if (!g_handler) {
            CloseCapture();
            core::Log("crash capture: IPC or exception observer could not be installed");
            return false;
        }
        core::Log("crash capture: single bounded first-chance snapshot armed; faults continue");
    }
    return true;
}

}
