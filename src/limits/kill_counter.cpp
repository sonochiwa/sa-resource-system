#include "limits/kill_counter.h"

#include "core/code_patch.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/limit_addresses.h"

#include <array>
#include <cstdint>
#include <cstring>

namespace limits {
namespace {

constexpr int32_t kModelCount = 20000;
constexpr int32_t kPlayers = 2;
constexpr uint8_t kCall = 0xE8;
constexpr uint8_t kNop = 0x90;
constexpr size_t kCallSize = 5;
constexpr size_t kCounterSize = 8;

using QueryFunction = int16_t(__cdecl*)(int32_t, int32_t);
using ResetFunction = void(__cdecl*)(int32_t);
using TotalFunction = int32_t(__cdecl*)(int32_t);

std::array<int16_t, kModelCount * kPlayers> g_kills = {};
QueryFunction g_query = nullptr;
ResetFunction g_reset = nullptr;
TotalFunction g_total = nullptr;

int16_t* Counter(uint32_t index) {
    if (index < static_cast<uint32_t>(game::kRegisteredKillModels * kPlayers)) {
        return reinterpret_cast<int16_t*>(game::kRegisteredKills) + index;
    }
    return index < g_kills.size() ? &g_kills[index] : nullptr;
}

void __cdecl CountKill(uint32_t index) {
    if (int16_t* counter = Counter(index)) {
        ++*counter;
    }
}

// Replaces inc word [eax*2+RegisteredKills]; every register is kept, as the
// code after the instruction expects.
__declspec(naked) void CountKillThunk() {
    __asm {
        pushad
        push eax
        call CountKill
        add esp, 4
        popad
        ret
    }
}

int16_t __cdecl QueryHook(int32_t modelId, int32_t player) {
    if (modelId >= game::kRegisteredKillModels && modelId < kModelCount && player >= 0 &&
        player < kPlayers) {
        return g_kills[static_cast<size_t>(modelId * kPlayers + player)];
    }
    return g_query(modelId, player);
}

void __cdecl ResetHook(int32_t player) {
    for (size_t i = static_cast<size_t>(player); i < g_kills.size(); i += kPlayers) {
        g_kills[i] = 0;
    }
    g_reset(player);
}

int32_t __cdecl TotalHook(int32_t player) {
    int32_t total = g_total(player);
    for (size_t i = static_cast<size_t>(player); i < g_kills.size(); i += kPlayers) {
        total += g_kills[i];
    }
    return total;
}

bool PatchCounter(const core::CodeSite& site) {
    uint8_t code[kCounterSize];
    const auto target = reinterpret_cast<uintptr_t>(&CountKillThunk);
    const int32_t relative = static_cast<int32_t>(target - (site.address + kCallSize));
    code[0] = kCall;
    std::memcpy(code + 1, &relative, sizeof(relative));
    std::memset(code + kCallSize, kNop, kCounterSize - kCallSize);
    return core::PatchCode(site, 0, code, sizeof(code));
}

}  // namespace

bool CreateKillCounterPatches() {
    for (const core::CodeSite& site : game::kKillCounters) {
        if (!core::VerifySite(site)) {
            core::Log("limits: kill counters left alone");
            return false;
        }
    }
    const bool hooked =
        core::CreatePatternHook(game::kQueryModelsKilledByPlayer,
                                reinterpret_cast<void*>(&QueryHook),
                                reinterpret_cast<void**>(&g_query)) &&
        core::CreatePatternHook(game::kResetModelsKilledByPlayer,
                                reinterpret_cast<void*>(&ResetHook),
                                reinterpret_cast<void**>(&g_reset)) &&
        core::CreatePatternHook(game::kFindTotalPedsKilledByPlayer,
                                reinterpret_cast<void*>(&TotalHook),
                                reinterpret_cast<void**>(&g_total));
    if (!hooked) {
        core::RemovePatternHook(game::kQueryModelsKilledByPlayer);
        core::RemovePatternHook(game::kResetModelsKilledByPlayer);
        core::RemovePatternHook(game::kFindTotalPedsKilledByPlayer);
        core::Log("limits: kill counters left alone");
        return false;
    }
    for (const core::CodeSite& site : game::kKillCounters) {
        PatchCounter(site);
    }
    return true;
}

}  // namespace limits
