#include "core/patch.h"

#include "core/log.h"

#include <windows.h>

#include <cstring>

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
    Log("%s @ 0x%06X: %s", site.name, static_cast<unsigned>(site.address),
        match ? "bytes match" : "bytes differ");
    return match;
}

}  // namespace core
