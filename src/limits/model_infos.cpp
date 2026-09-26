#include "limits/model_infos.h"

#include "core/log.h"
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
    const core::PatternSite& add;
    const core::PatternSite& constructor;
    size_t size;
    AddModelFunction original;
};

Kind g_kinds[] = {
    {game::kAddAtomicModel, game::kAtomicModelInfoCtor, game::kAtomicModelInfoSize, nullptr},
    {game::kAddDamageAtomicModel, game::kDamageAtomicModelInfoCtor,
     game::kDamageAtomicModelInfoSize, nullptr},
    {game::kAddTimeModel, game::kTimeModelInfoCtor, game::kTimeModelInfoSize, nullptr},
    {game::kAddWeaponModel, game::kWeaponModelInfoCtor, game::kWeaponModelInfoSize, nullptr},
    {game::kAddClumpModel, game::kClumpModelInfoCtor, game::kClumpModelInfoSize, nullptr},
    {game::kAddVehicleModel, game::kVehicleModelInfoCtor, game::kVehicleModelInfoSize, nullptr},
    {game::kAddPedModel, game::kPedModelInfoCtor, game::kPedModelInfoSize, nullptr},
};

// Room past the class for plugins that append data to model infos they see
// constructed (SilentPatch hooks the vehicle constructor).
constexpr size_t kSlack = 0x100;

int32_t g_claimed = -1;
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

template <size_t Index>
void* __cdecl AddModelHook(int32_t modelId) {
    if (modelId == g_claimed) {
        g_claimed = -1;
        return CreateOwned(g_kinds[Index], modelId);
    }
    return g_kinds[Index].original(modelId);
}

constexpr AddModelFunction kHooks[] = {&AddModelHook<0>, &AddModelHook<1>, &AddModelHook<2>,
                                       &AddModelHook<3>, &AddModelHook<4>, &AddModelHook<5>,
                                       &AddModelHook<6>};
static_assert(std::size(kHooks) == std::size(g_kinds));

}  // namespace

bool CreateModelInfoHooks() {
    for (const Kind& kind : g_kinds) {
        if (!core::VerifyPattern(kind.constructor)) {
            core::Log("limits: model info hooks not installed");
            return false;
        }
    }
    size_t created = 0;
    for (; created < std::size(g_kinds); ++created) {
        Kind& kind = g_kinds[created];
        if (!core::CreatePatternHook(kind.add, reinterpret_cast<void*>(kHooks[created]),
                                     reinterpret_cast<void**>(&kind.original))) {
            break;
        }
    }
    if (created != std::size(g_kinds)) {
        for (size_t i = 0; i < created; ++i) {
            core::RemovePatternHook(g_kinds[i].add);
        }
        core::Log("limits: model info hooks not installed");
        return false;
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
