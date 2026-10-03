#include "limits/model_infos.h"

#include "core/call_redirect.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/loader_addresses.h"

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

using ShutDownFunction = void(__cdecl*)();

int32_t g_claimed = -1;
ShutDownFunction g_shutDown = nullptr;
bool g_installed = false;
// Model infos are never freed: the game keeps pointers to them until exit.
std::vector<std::unique_ptr<uint64_t[]>> g_owned;

// The game's stores (CStore<T, N>) hold their model infos back to back,
// each exactly its class's size, so nothing lies past a model info's class:
// plugins that change model infos keep to the class's fields (SilentPatch,
// which hooks the vehicle model info's Init, reuses fields of the class).
void* CreateOwned(const Kind& kind, int32_t modelId) {
    const size_t words = (kind.size + sizeof(uint64_t) - 1) / sizeof(uint64_t);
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
        if (!core::CallSiteUsable(call.site)) {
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
        core::RedirectCall(kCallSites[i].site, reinterpret_cast<void*>(kReplacements[i]),
                           reinterpret_cast<void**>(&g_previous[i]));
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
