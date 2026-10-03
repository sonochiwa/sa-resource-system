#include "core/call_redirect.h"

#include "core/code_patch.h"
#include "core/log.h"

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <cwchar>

namespace core {
namespace {

constexpr uint8_t kCall = 0xE8;
constexpr size_t kCallSize = 5;
constexpr DWORD kExecutable =
    PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;

// The file name of the loaded module whose image holds executable code at
// address; false for memory that is no module's code.
bool CodeModule(uintptr_t address, wchar_t (&name)[MAX_PATH]) {
    MEMORY_BASIC_INFORMATION info = {};
    HMODULE module = nullptr;
    wchar_t path[MAX_PATH] = {};
    if (VirtualQuery(reinterpret_cast<const void*>(address), &info, sizeof(info)) !=
            sizeof(info) ||
        info.State != MEM_COMMIT || info.Type != MEM_IMAGE || (info.Protect & kExecutable) == 0 ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(address), &module) ||
        !GetModuleFileNameW(module, path, MAX_PATH)) {
        return false;
    }
    const wchar_t* leaf = std::wcsrchr(path, L'\\');
    wcsncpy_s(name, leaf ? leaf + 1 : path, _TRUNCATE);
    return true;
}

}  // namespace

void* CallTarget(uintptr_t address) {
    int32_t relative = 0;
    std::memcpy(&relative, reinterpret_cast<const void*>(address + 1), sizeof(relative));
    return reinterpret_cast<void*>(address + kCallSize + static_cast<uintptr_t>(relative));
}

bool CallSiteUsable(const CodeSite& site) {
    if (VerifySite(site)) {
        return true;
    }
    if (!IsReadable(site.address, kCallSize) ||
        *reinterpret_cast<const uint8_t*>(site.address) != kCall) {
        return false;
    }
    const auto target = reinterpret_cast<uintptr_t>(CallTarget(site.address));
    wchar_t module[MAX_PATH] = {};
    if (!CodeModule(target, module)) {
        Log("%s: a call to 0x%08X, which is no module's code; left alone", site.name,
            static_cast<unsigned>(target));
        return false;
    }
    Log("%s: already redirected to 0x%08X in %ls; chained", site.name,
        static_cast<unsigned>(target), module);
    return true;
}

bool RedirectCall(const CodeSite& site, void* replacement, void** previous) {
    if (!CallSiteUsable(site)) {
        return false;
    }
    uint8_t current[kCallSize];
    std::memcpy(current, reinterpret_cast<const void*>(site.address), kCallSize);
    const CodeSite now = {site.name, site.address, reinterpret_cast<const char*>(current),
                          kCallSize};
    const auto target = reinterpret_cast<uintptr_t>(replacement);
    const int32_t relative = static_cast<int32_t>(target - (site.address + kCallSize));
    uint8_t code[kCallSize] = {kCall};
    std::memcpy(code + 1, &relative, sizeof(relative));
    // The previous target is in place before the new call can run.
    *previous = CallTarget(site.address);
    return PatchCode(now, 0, code, sizeof(code));
}

}  // namespace core
