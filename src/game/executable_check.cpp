#include "game/executable_check.h"

#include "core/log.h"
#include "core/patch.h"
#include "game/addresses.h"

#include <windows.h>

namespace game {
namespace {

constexpr uintptr_t kImageBase = 0x400000;

bool MatchesPeIdentity() {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (base != kImageBase || !core::IsReadable(base, sizeof(IMAGE_DOS_HEADER))) {
        return false;
    }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const uintptr_t ntAddress = base + static_cast<uintptr_t>(dos->e_lfanew);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE ||
        !core::IsReadable(ntAddress, sizeof(IMAGE_NT_HEADERS32))) {
        return false;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(ntAddress);
    return nt->Signature == IMAGE_NT_SIGNATURE &&
           nt->FileHeader.TimeDateStamp == kTimeDateStamp &&
           nt->OptionalHeader.SizeOfImage == kSizeOfImage;
}

bool VerifyAll(const core::CodeSite* sites, size_t count) {
    bool allMatch = true;
    for (size_t i = 0; i < count; ++i) {
        allMatch = core::VerifySite(sites[i]) && allMatch;
    }
    return allMatch;
}

}  // namespace

bool VerifyExecutable() {
    if (!MatchesPeIdentity()) {
        core::Log("gta_sa.exe is not GTA San Andreas 1.0 US; the plugin stays inactive");
        return false;
    }
    const bool rwMatch = VerifyAll(kRwFunctions, kRwFunctionCount);
    const bool gameMatch = VerifyAll(kGameFunctions, kGameFunctionCount);
    if (!rwMatch || !gameMatch) {
        core::Log("unexpected code in gta_sa.exe; the plugin stays inactive");
        return false;
    }
    return true;
}

}  // namespace game
