#include "core/code_patch.h"

#include "core/log.h"

#include <windows.h>

#include <cstring>

namespace core {

bool PatchCode(const CodeSite& site, size_t offset, const void* bytes, size_t size) {
    if (!VerifySite(site)) {
        Log("%s: not patched", site.name);
        return false;
    }
    void* target = reinterpret_cast<void*>(site.address + offset);
    DWORD protect = 0;
    if (!VirtualProtect(target, size, PAGE_EXECUTE_READWRITE, &protect)) {
        Log("%s: VirtualProtect failed (error %lu)", site.name, GetLastError());
        return false;
    }
    std::memcpy(target, bytes, size);
    VirtualProtect(target, size, protect, &protect);
    FlushInstructionCache(GetCurrentProcess(), target, size);
    return true;
}

}  // namespace core
