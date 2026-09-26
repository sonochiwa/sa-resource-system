#include "core/patch.h"

#include "core/log.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>

namespace core {
namespace {

constexpr DWORD kReadableProtect = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                   PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                                   PAGE_EXECUTE_WRITECOPY;

}  // namespace

bool IsReadable(uintptr_t address, size_t size) {
    MEMORY_BASIC_INFORMATION info = {};
    if (VirtualQuery(reinterpret_cast<const void*>(address), &info, sizeof(info)) !=
        sizeof(info)) {
        return false;
    }
    if (info.State != MEM_COMMIT || (info.Protect & kReadableProtect) == 0 ||
        (info.Protect & PAGE_GUARD) != 0) {
        return false;
    }
    const uintptr_t regionEnd = reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize;
    return address + size <= regionEnd;
}

bool VerifySite(const CodeSite& site) {
    const bool match = IsReadable(site.address, site.size) &&
                       std::memcmp(reinterpret_cast<const void*>(site.address), site.bytes,
                                   site.size) == 0;
    if (match) {
        Log("%s @ 0x%06X: bytes match", site.name, static_cast<unsigned>(site.address));
        return true;
    }
    const auto* bytes = reinterpret_cast<const uint8_t*>(site.address);
    std::string found;
    for (size_t i = 0; i < site.size && IsReadable(site.address + i, 1); ++i) {
        char text[4];
        std::snprintf(text, sizeof(text), " %02X", bytes[i]);
        found += text;
    }
    Log("%s @ 0x%06X: bytes differ, found%s", site.name, static_cast<unsigned>(site.address),
        found.c_str());
    return false;
}

bool IsForeignDetour(const CodeSite& site) {
    constexpr uint8_t kJumpRel32 = 0xE9;
    constexpr size_t kJumpSize = 5;
    if (!IsReadable(site.address, kJumpSize) ||
        *reinterpret_cast<const uint8_t*>(site.address) != kJumpRel32) {
        return false;
    }
    int32_t offset = 0;
    std::memcpy(&offset, reinterpret_cast<const void*>(site.address + 1), sizeof(offset));
    const uintptr_t target = site.address + kJumpSize + static_cast<uintptr_t>(offset);
    HMODULE module = nullptr;
    wchar_t path[MAX_PATH] = {};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(target), &module) ||
        module == GetModuleHandleW(nullptr) || !GetModuleFileNameW(module, path, MAX_PATH)) {
        return false;
    }
    const wchar_t* name = std::wcsrchr(path, L'\\');
    Log("%s @ 0x%06X: detoured into %ls; hooking over it", site.name,
        static_cast<unsigned>(site.address), name ? name + 1 : path);
    return true;
}

}  // namespace core
