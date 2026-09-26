#include "limits/model_infos.h"

#include "core/code_patch.h"
#include "core/log.h"
#include "core/patch.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/loader_addresses.h"

#include <cstring>
#include <iterator>
#include <memory>
#include <vector>

namespace limits {
namespace {

using AddModelFunction = void*(__cdecl*)(int32_t);
using ConstructorFunction = void*(__thiscall*)(void*);
using InitFunction = void(__thiscall*)(void*);

struct Kind {
    uintptr_t add;
    const core::PatternSite& constructor;
    size_t size;
};

enum KindIndex : size_t {
    kAtomic, kDamageAtomic, kTime, kWeapon, kClump, kVehicle, kPed, kKindCount,
};

const Kind kKinds[] = {
    {game::kAddAtomicModel, game::kAtomicModelInfoCtor, game::kAtomicModelInfoSize},
    {game::kAddDamageAtomicModel, game::kDamageAtomicModelInfoCtor,
     game::kDamageAtomicModelInfoSize},
    {game::kAddTimeModel, game::kTimeModelInfoCtor, game::kTimeModelInfoSize},
    {game::kAddWeaponModel, game::kWeaponModelInfoCtor, game::kWeaponModelInfoSize},
    {game::kAddClumpModel, game::kClumpModelInfoCtor, game::kClumpModelInfoSize},
    {game::kAddVehicleModel, game::kVehicleModelInfoCtor, game::kVehicleModelInfoSize},
    {game::kAddPedModel, game::kPedModelInfoCtor, game::kPedModelInfoSize},
};
static_assert(std::size(kKinds) == kKindCount);

// Room past the class for plugins that append data to model infos they see
// constructed (SilentPatch hooks the vehicle constructor).
constexpr size_t kSlack = 0x100;
constexpr uint8_t kCall = 0xE8;
constexpr size_t kCallSize = 5;

using ShutDownFunction = void(__cdecl*)();

int32_t g_claimed = -1;
ShutDownFunction g_shutDown = nullptr;
bool g_installed = false;
// Model infos are never freed: the game keeps pointers to them until exit.
std::vector<std::unique_ptr<uint64_t[]>> g_owned;

void* CreateOwned(const Kind& kind, int32_t modelId) {
    const size_t words = (kind.size + kSlack + sizeof(uint64_t) - 1) / sizeof(uint64_t);
    g_owned.push_back(std::make_unique<uint64_t[]>(words));
    void* modelInfo = g_owned.back().get();
    reinterpret_cast<ConstructorFunction>(kind.constructor.address)(modelInfo);
    const uintptr_t vtable = *static_cast<uintptr_t*>(modelInfo);
    (*reinterpret_cast<InitFunction*>(vtable + game::kModelInfoInit))(modelInfo);
    reinterpret_cast<void**>(game::kModelInfoPointers)[modelId] = modelInfo;
    core::Log("limits: model %d: model info in plugin memory", modelId);
    return modelInfo;
}

struct CallSite {
    const core::CodeSite& site;
    size_t kind;
};

// The call sites, and the function each called before it was redirected:
// Add*Model itself or the replacement another plugin (Open Limit Adjuster)
// put there.
const CallSite kCallSites[] = {
    {game::kAddAtomicModelCall, kAtomic},
    {game::kAddDamageAtomicModelCall, kDamageAtomic},
    {game::kAddTimeModelCall, kTime},
    {game::kAddWeaponModelCall, kWeapon},
    {game::kAddClumpModelCall, kClump},
    {game::kAddAnimatedClumpModelCall, kClump},
    {game::kAddVehicleModelCall, kVehicle},
    {game::kAddPedModelCall, kPed},
};
constexpr size_t kCallSiteCount = std::size(kCallSites);
AddModelFunction g_previous[kCallSiteCount] = {};

template <size_t Index>
void* __cdecl AddModel(int32_t modelId) {
    if (modelId == g_claimed) {
        g_claimed = -1;
        return CreateOwned(kKinds[kCallSites[Index].kind], modelId);
    }
    return g_previous[Index](modelId);
}

constexpr AddModelFunction kReplacements[] = {
    &AddModel<0>, &AddModel<1>, &AddModel<2>, &AddModel<3>,
    &AddModel<4>, &AddModel<5>, &AddModel<6>, &AddModel<7>,
};
static_assert(std::size(kReplacements) == kCallSiteCount);

uintptr_t CallTarget(uintptr_t site) {
    int32_t relative = 0;
    std::memcpy(&relative, reinterpret_cast<const void*>(site + 1), sizeof(relative));
    return site + kCallSize + static_cast<uintptr_t>(relative);
}

// The vanilla call, or a call another plugin redirected (logged).
bool CallSiteUsable(const core::CodeSite& site) {
    if (core::VerifySite(site)) {
        return true;
    }
    if (!core::IsReadable(site.address, kCallSize) ||
        *reinterpret_cast<const uint8_t*>(site.address) != kCall) {
        return false;
    }
    core::Log("%s: already redirected to 0x%08X; chained", site.name,
              static_cast<unsigned>(CallTarget(site.address)));
    return true;
}

bool PatchCall(size_t index) {
    const core::CodeSite& site = kCallSites[index].site;
    g_previous[index] = reinterpret_cast<AddModelFunction>(CallTarget(site.address));
    uint8_t code[kCallSize];
    const auto target = reinterpret_cast<uintptr_t>(kReplacements[index]);
    const int32_t relative = static_cast<int32_t>(target - (site.address + kCallSize));
    code[0] = kCall;
    std::memcpy(code + 1, &relative, sizeof(relative));
    uint8_t current[kCallSize];
    std::memcpy(current, reinterpret_cast<const void*>(site.address), kCallSize);
    const core::CodeSite now = {site.name, site.address, reinterpret_cast<const char*>(current),
                                kCallSize};
    return core::PatchCode(now, 0, code, sizeof(code));
}
// The stores shut their model infos down here; plugin-owned ones must too,
// or their clumps outlive the RenderWare plugins that destroy them.
void __cdecl ShutDownHook() {
    for (const std::unique_ptr<uint64_t[]>& owned : g_owned) {
        void* modelInfo = owned.get();
        const uintptr_t vtable = *static_cast<uintptr_t*>(modelInfo);
        (*reinterpret_cast<InitFunction*>(vtable + game::kModelInfoShutdown))(modelInfo);
    }
    g_shutDown();
}

}  // namespace

bool CreateModelInfoHooks() {
    for (const Kind& kind : kKinds) {
        if (!core::VerifyPattern(kind.constructor)) {
            core::Log("limits: model info calls left alone");
            return false;
        }
    }
    for (const CallSite& call : kCallSites) {
        if (!CallSiteUsable(call.site)) {
            core::Log("limits: model info calls left alone");
            return false;
        }
    }
    if (!core::CreatePatternHook(game::kModelInfoShutDown, reinterpret_cast<void*>(&ShutDownHook),
                                 reinterpret_cast<void**>(&g_shutDown))) {
        core::Log("limits: model info calls left alone");
        return false;
    }
    for (size_t i = 0; i < kCallSiteCount; ++i) {
        PatchCall(i);
    }
    g_installed = true;
    return true;
}

bool ClaimModelInfo(int32_t modelId) {
    if (!g_installed) {
        return false;
    }
    g_claimed = modelId;
    return true;
}

}  // namespace limits
