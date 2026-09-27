#include "vehicle/parent_switches.h"

#include "core/code_patch.h"
#include "core/patch.h"
#include "game/parent_addresses.h"

#include <cstring>

namespace vehicle {
namespace {

constexpr uint8_t kCall = 0xE8;
constexpr uint8_t kNop = 0x90;
constexpr size_t kCallSize = 5;

ModelMap g_map = nullptr;

int32_t __cdecl MappedModel(int32_t modelId) {
    return g_map ? g_map(modelId) : modelId;
}

// Replaces movsx eax,[esi+22h]; lea edi,[eax-407] (FIRETRUK, the first
// case of the siren switch).
__declspec(naked) void SirenSwitchModel() {
    __asm {
        push ecx
        push edx
        movsx eax, word ptr [esi + 22h]
        push eax
        call MappedModel
        add esp, 4
        pop edx
        pop ecx
        lea edi, [eax - 197h]
        ret
    }
}

// Replaces movsx eax,[edi+22h]; add eax,-446 (SQUALO, the first boat case).
__declspec(naked) void BoatSwitchModel() {
    __asm {
        push ecx
        push edx
        movsx eax, word ptr [edi + 22h]
        push eax
        call MappedModel
        add esp, 4
        pop edx
        pop ecx
        add eax, -1BEh
        ret
    }
}

// Replaces mov ax,[edi+22h]; cmp ax,1A1h (LEVIATHN); the upper half of eax
// is kept, as mov ax leaves it.
__declspec(naked) void BuoyancySwitchModel() {
    __asm {
        push eax
        push ecx
        push edx
        movsx eax, word ptr [edi + 22h]
        push eax
        call MappedModel
        add esp, 4
        pop edx
        pop ecx
        mov word ptr [esp], ax
        pop eax
        cmp ax, 1A1h
        ret
    }
}

struct SwitchSite {
    const core::CodeSite& site;
    void (*stub)();
};

const SwitchSite kSwitchSites[] = {
    {game::kPreRenderSirenSwitch, &SirenSwitchModel},
    {game::kPreCalcSetupBoatSwitch, &BoatSwitchModel},
    {game::kBuoyancyBoatSwitch, &BoatSwitchModel},
    {game::kPreCalcSetupOtherSwitch, &BuoyancySwitchModel},
};

}  // namespace

bool VerifySwitchSites() {
    for (const SwitchSite& entry : kSwitchSites) {
        if (!core::VerifySite(entry.site)) {
            return false;
        }
    }
    return true;
}

bool PatchSwitchSites(ModelMap map) {
    g_map = map;
    bool patched = true;
    for (const SwitchSite& entry : kSwitchSites) {
        uint8_t code[16];
        const uintptr_t address = entry.site.address;
        const int32_t relative = static_cast<int32_t>(reinterpret_cast<uintptr_t>(entry.stub) -
                                                      (address + kCallSize));
        code[0] = kCall;
        std::memcpy(code + 1, &relative, sizeof(relative));
        std::memset(code + kCallSize, kNop, sizeof(code) - kCallSize);
        patched = core::PatchCode(entry.site, 0, code, entry.site.size) && patched;
    }
    return patched;
}

}  // namespace vehicle
