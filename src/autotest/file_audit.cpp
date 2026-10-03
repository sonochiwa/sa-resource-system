#include "autotest/file_audit.h"

#include "autotest/legacy_files.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/module.h"
#include "core/pattern_hook.h"
#include "game/audit_addresses.h"
#include "game/loader_addresses.h"
#include "vfs/stream_probe.h"

#include <windows.h>

#include <intrin.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>

namespace autotest {
namespace {

constexpr wchar_t kVariable[] = L"RESOURCESYSTEM_FILE_AUDIT";
// Legacy opens logged per file as they happen; later ones are only counted.
constexpr uint32_t kLoggedOpensPerFile = 3;
// gta_sa.exe code: .text up to the Hoodlum sections' end.
constexpr uintptr_t kGameCodeStart = 0x401000;
constexpr uintptr_t kGameCodeEnd = 0x1577000;
// Stack words searched for the game code that led to an open.
constexpr size_t kStackWords = 128;
constexpr DWORD kPathCapacity = 1024;

using CreateFileAFunction = HANDLE(WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD,
                                            DWORD, HANDLE);
using CreateFileWFunction = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD,
                                            DWORD, HANDLE);
using FopenFunction = void*(__cdecl*)(const char*, const char*);
using CdStreamOpenFunction = int32_t(__cdecl*)(const char*);

struct Record {
    uint32_t count = 0;
    bool present = false;
    const char* api = "";
    const char* phase = "";
    std::string caller;
};

CreateFileAFunction g_createFileA = nullptr;
CreateFileWFunction g_createFileW = nullptr;
FopenFunction g_fopen = nullptr;
CdStreamOpenFunction g_cdStreamOpen = nullptr;

bool g_active = false;
bool g_startedLate = false;
std::atomic<const char*> g_phase = "start-up";
std::wstring g_gamePrefix;
std::mutex g_mutex;
std::map<std::string, Record> g_legacy;
std::map<std::string, uint32_t> g_kept;
uint32_t g_contentOpens = 0;
uint32_t g_cacheOpens = 0;
// Set while an outer hook records an open, so the open it passes on to the
// system is not counted a second time.
thread_local bool t_recording = false;

std::string DescribeAddress(uintptr_t address) {
    HMODULE module = nullptr;
    wchar_t path[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(address), &module)) {
        GetModuleFileNameW(module, path, MAX_PATH);
    }
    std::wstring name(path);
    name.erase(0, name.find_last_of(L"\\/") + 1);
    char text[64] = {};
    std::snprintf(text, sizeof(text), "+0x%X",
                  static_cast<unsigned>(address - reinterpret_cast<uintptr_t>(module)));
    return core::Narrow(name) + (module ? text : "");
}

// The caller, and when it is no game code the first return address into
// the game found on the stack above it.
std::string DescribeCaller(uintptr_t caller, const uintptr_t* stack) {
    std::string text = DescribeAddress(caller);
    if (caller >= kGameCodeStart && caller < kGameCodeEnd) {
        return text;
    }
    for (size_t i = 0; i < kStackWords && core::IsReadable(reinterpret_cast<uintptr_t>(stack + i),
                                                          sizeof(uintptr_t)); ++i) {
        if (stack[i] >= kGameCodeStart && stack[i] < kGameCodeEnd) {
            char game[32] = {};
            std::snprintf(game, sizeof(game), ", game 0x%08X", static_cast<unsigned>(stack[i]));
            return text + game;
        }
    }
    return text;
}

// The path relative to the game directory in UTF-8, or empty for a file
// outside it (and for devices).
std::string GameRelativePath(const std::wstring& path) {
    wchar_t full[kPathCapacity] = {};
    const DWORD length = GetFullPathNameW(path.c_str(), kPathCapacity, full, nullptr);
    if (length == 0 || length >= kPathCapacity) {
        return {};
    }
    std::wstring resolved(full, length);
    if (resolved.rfind(L"\\\\?\\", 0) == 0) {
        resolved.erase(0, 4);
    }
    if (resolved.size() <= g_gamePrefix.size() ||
        _wcsnicmp(resolved.c_str(), g_gamePrefix.c_str(), g_gamePrefix.size()) != 0) {
        return {};
    }
    return core::Narrow(resolved.substr(g_gamePrefix.size()));
}

void Note(const std::wstring& path, const char* api, uintptr_t caller,
          const uintptr_t* stack) {
    const std::string relative = GameRelativePath(path);
    if (relative.empty()) {
        return;
    }
    const std::string key = GamePathKey(relative);
    const bool legacy = IsLegacyFile(key);
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!legacy) {
        if (key.rfind("content/", 0) == 0) {
            ++g_contentOpens;
        } else if (key.rfind("cache/", 0) == 0) {
            ++g_cacheOpens;
        } else {
            ++g_kept[key];
        }
        return;
    }
    // An attempt on a file that is gone counts as much as an open: in a game
    // without the legacy files it means something still wants one.
    const bool present = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    Record& record = g_legacy[key];
    const char* phase = g_phase.load();
    if (record.count++ == 0) {
        record.api = api;
        record.phase = phase;
        record.caller = DescribeCaller(caller, stack);
        record.present = present;
    }
    if (record.count <= kLoggedOpensPerFile) {
        core::Log("file audit: LEGACY %s %s by %s from %s during %s", relative.c_str(),
                  present ? "opened" : "tried (absent)", api,
                  DescribeCaller(caller, stack).c_str(), phase);
    }
}

// CreateFileA reads its path in the ANSI code page.
std::wstring WidePath(const char* path) {
    wchar_t wide[kPathCapacity] = {};
    const int length =
        MultiByteToWideChar(CP_ACP, 0, path, -1, wide, static_cast<int>(kPathCapacity));
    return length > 0 ? std::wstring(wide) : std::wstring();
}

// Records the open once, at the outermost hook, and runs the original with
// the inner hooks quiet.
template <typename Function>
auto Recorded(const wchar_t* widePath, const char* narrowPath, const char* api, uintptr_t caller,
              const uintptr_t* stack, Function original) {
    if (t_recording) {
        return original();
    }
    t_recording = true;
    if (widePath || narrowPath) {
        Note(widePath ? std::wstring(widePath) : WidePath(narrowPath), api, caller, stack);
    }
    auto result = original();
    t_recording = false;
    return result;
}

HANDLE WINAPI CreateFileAHook(LPCSTR path, DWORD access, DWORD share,
                              LPSECURITY_ATTRIBUTES security, DWORD disposition, DWORD flags,
                              HANDLE templateFile) {
    return Recorded(nullptr, path, "CreateFileA", reinterpret_cast<uintptr_t>(_ReturnAddress()),
                    static_cast<const uintptr_t*>(_AddressOfReturnAddress()), [&] {
                        return g_createFileA(path, access, share, security, disposition, flags,
                                             templateFile);
                    });
}

HANDLE WINAPI CreateFileWHook(LPCWSTR path, DWORD access, DWORD share,
                              LPSECURITY_ATTRIBUTES security, DWORD disposition, DWORD flags,
                              HANDLE templateFile) {
    return Recorded(path, nullptr, "CreateFileW", reinterpret_cast<uintptr_t>(_ReturnAddress()),
                    static_cast<const uintptr_t*>(_AddressOfReturnAddress()), [&] {
                        return g_createFileW(path, access, share, security, disposition, flags,
                                             templateFile);
                    });
}

void* __cdecl FopenHook(const char* path, const char* mode) {
    return Recorded(nullptr, path, "fopen", reinterpret_cast<uintptr_t>(_ReturnAddress()),
                    static_cast<const uintptr_t*>(_AddressOfReturnAddress()),
                    [&] { return g_fopen(path, mode); });
}

int32_t __cdecl CdStreamOpenHook(const char* path) {
    return Recorded(nullptr, path, "CdStreamOpen", reinterpret_cast<uintptr_t>(_ReturnAddress()),
                    static_cast<const uintptr_t*>(_AddressOfReturnAddress()),
                    [&] { return g_cdStreamOpen(path); });
}

void* SystemExport(const wchar_t* module, const char* name) {
    const HMODULE handle = GetModuleHandleW(module);
    return handle ? reinterpret_cast<void*>(GetProcAddress(handle, name)) : nullptr;
}

}  // namespace

bool CreateFileAuditHooks() {
    wchar_t value[16] = {};
    const DWORD length = GetEnvironmentVariableW(kVariable, value, 16);
    if (length == 0 || length >= 16) {
        return false;
    }
    g_gamePrefix = core::GameDirectory() + L"\\";
    // CdStreamInit allocates the CdStream array right before it opens
    // MODELS\GTA3.IMG to probe for overlapped reads; a redirected probe
    // waits for these hooks, so only an unredirected one can be missed.
    g_startedLate = !vfs::StreamProbeWaits() &&
                    *reinterpret_cast<void* const*>(game::kCdStreams) != nullptr;
    const bool system =
        core::CreateAddressHook("CreateFileA", SystemExport(L"kernelbase.dll", "CreateFileA"),
                                reinterpret_cast<void*>(&CreateFileAHook),
                                reinterpret_cast<void**>(&g_createFileA)) &&
        core::CreateAddressHook("CreateFileW", SystemExport(L"kernelbase.dll", "CreateFileW"),
                                reinterpret_cast<void*>(&CreateFileWHook),
                                reinterpret_cast<void**>(&g_createFileW));
    if (!system) {
        core::Log("file audit: the CreateFile hooks failed; no audit");
        return false;
    }
    const bool game =
        core::CreatePatternHook(game::kCrtFopen, reinterpret_cast<void*>(&FopenHook),
                                reinterpret_cast<void**>(&g_fopen)) &&
        core::CreatePatternHook(game::kCdStreamOpen, reinterpret_cast<void*>(&CdStreamOpenHook),
                                reinterpret_cast<void**>(&g_cdStreamOpen));
    g_active = true;
    core::Log("file audit: %ls=%ls; %s; the CdStreamInit probe %s", kVariable, value,
              game ? "fopen and CdStreamOpen hooked" : "only CreateFile hooked",
              g_startedLate ? "had already run" : "is audited");
    return true;
}

bool FileAuditActive() {
    return g_active;
}

void SetAuditPhase(const char* phase) {
    g_phase = phase;
    if (g_active) {
        core::Log("file audit: phase %s", phase);
    }
}

bool FinishFileAudit() {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (const auto& [path, count] : g_kept) {
        core::Log("file audit: kept %s (%u opens)", path.c_str(), count);
    }
    core::Log("file audit: %u opens under content, %u under cache", g_contentOpens, g_cacheOpens);
    if (g_startedLate) {
        core::Log("file audit: CdStreamInit ran before the hooks, so its probe open is not "
                  "part of this audit");
    }
    for (const auto& [path, record] : g_legacy) {
        core::Log("file audit: legacy %s%s: %u opens, first by %s from %s during %s",
                  path.c_str(), record.present ? "" : " (absent)", record.count, record.api,
                  record.caller.c_str(), record.phase);
    }
    const bool passed = g_legacy.empty();
    core::Log("file audit: %s, %u legacy files opened", passed ? "PASS" : "FAIL",
              static_cast<unsigned>(g_legacy.size()));
    return passed;
}

}  // namespace autotest
