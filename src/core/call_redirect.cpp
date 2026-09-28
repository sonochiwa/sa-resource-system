#include "core/call_redirect.h"

#include "core/code_patch.h"
#include "core/log.h"

#include <cstdint>
#include <cstring>

namespace core {
namespace {

constexpr uint8_t kCall = 0xE8;
constexpr size_t kCallSize = 5;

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
    Log("%s: already redirected to 0x%08X; chained", site.name,
        static_cast<unsigned>(reinterpret_cast<uintptr_t>(CallTarget(site.address))));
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
