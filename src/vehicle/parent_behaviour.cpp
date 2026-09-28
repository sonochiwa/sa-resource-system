#include "vehicle/parent_behaviour.h"

#include "core/code_patch.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/parent_addresses.h"
#include "vehicle/parent_switches.h"

#include <windows.h>

#include <cstring>
#include <iterator>
#include <vector>

namespace vehicle {
namespace {

constexpr int32_t kModelCount = 20000;
constexpr int32_t kFirstVehicle = 400;
constexpr int32_t kLastVanillaVehicle = 611;

// Parent model by model ID, -1 for none; empty until parents are known.
std::vector<int16_t> g_parents;

int16_t& EntityModel(void* entity) {
    return *reinterpret_cast<int16_t*>(static_cast<uint8_t*>(entity) + game::kEntityModel);
}

// Gives an entity its parent's model ID until the scope ends.
class ModelAlias {
public:
    explicit ModelAlias(void* entity) {
        if (!entity || g_parents.empty()) {
            return;
        }
        const int16_t model = EntityModel(entity);
        const int32_t parent = BehaviourModel(model);
        if (parent != model) {
            entity_ = entity;
            saved_ = model;
            EntityModel(entity) = static_cast<int16_t>(parent);
        }
    }
    ~ModelAlias() {
        if (entity_) {
            EntityModel(entity_) = saved_;
        }
    }
    ModelAlias(const ModelAlias&) = delete;
    ModelAlias& operator=(const ModelAlias&) = delete;

private:
    void* entity_ = nullptr;
    int16_t saved_ = 0;
};

enum HookIndex : size_t {
    kLaw, kSiren, kAutoAim, kNumGuns, kGunsRate, kFireGuns, kWeapons, kOrdnanceRate,
    kSetDriver, kRemoveDriver, kGunsPosition, kOrdnancePosition, kSelectWeapon, kFireMissile,
    kFiringStatus, kTowBar, kTowHitch, kAudioInitialise, kAircraftAudio, kPoliceOccupants,
    kRoadBlockPeds, kPedInCar, kHookCount,
};

void* g_originals[kHookCount] = {};

// A __thiscall method of the vehicle; stack arguments pass through as they
// are.
template <size_t Index, typename Result, typename... Args>
Result __fastcall VehicleMethod(void* vehicle, void* edx, Args... args) {
    ModelAlias alias(vehicle);
    using Function = Result(__fastcall*)(void*, void*, Args...);
    return reinterpret_cast<Function>(g_originals[Index])(vehicle, edx, args...);
}

// A __cdecl function whose first argument is the vehicle.
template <size_t Index, typename Result, typename... Args>
Result __cdecl VehicleFunction(void* vehicle, Args... args) {
    ModelAlias alias(vehicle);
    using Function = Result(__cdecl*)(void*, Args...);
    return reinterpret_cast<Function>(g_originals[Index])(vehicle, args...);
}

using TowFunction = bool(__fastcall*)(void*, void*, void*, uint32_t, void*);

bool __fastcall TowBarHook(void* vehicle, void* edx, void* position, uint32_t ignoreModel,
                           void* attachTo) {
    ModelAlias alias(vehicle);
    ModelAlias other(attachTo);
    return reinterpret_cast<TowFunction>(g_originals[kTowBar])(vehicle, edx, position,
                                                              ignoreModel, attachTo);
}

bool __fastcall TowHitchHook(void* trailer, void* edx, void* position, uint32_t checkModel,
                             void* tower) {
    ModelAlias alias(tower);
    return reinterpret_cast<TowFunction>(g_originals[kTowHitch])(trailer, edx, position,
                                                                checkModel, tower);
}

using AudioFunction = void(__fastcall*)(void*, void*, void*);

void __fastcall AudioInitialiseHook(void* audio, void* edx, void* entity) {
    ModelAlias alias(entity);
    reinterpret_cast<AudioFunction>(g_originals[kAudioInitialise])(audio, edx, entity);
}

void __fastcall AircraftAudioHook(void* audio, void* edx, void* params) {
    ModelAlias alias(*reinterpret_cast<void**>(static_cast<uint8_t*>(params) +
                                               game::kVehicleParamsVehicle));
    reinterpret_cast<AudioFunction>(g_originals[kAircraftAudio])(audio, edx, params);
}

struct Hook {
    const core::PatternSite& site;
    void* detour;
};

const Hook kHooks[] = {
    {game::kIsLawEnforcementVehicle, reinterpret_cast<void*>(&VehicleMethod<kLaw, bool>)},
    {game::kUsesSiren, reinterpret_cast<void*>(&VehicleMethod<kSiren, bool>)},
    {game::kGetPlaneGunsAutoAimAngle, reinterpret_cast<void*>(&VehicleMethod<kAutoAim, float>)},
    {game::kGetPlaneNumGuns, reinterpret_cast<void*>(&VehicleMethod<kNumGuns, int32_t>)},
    {game::kGetPlaneGunsRateOfFire,
     reinterpret_cast<void*>(&VehicleMethod<kGunsRate, uint32_t>)},
    {game::kFirePlaneGuns, reinterpret_cast<void*>(&VehicleMethod<kFireGuns, void>)},
    {game::kProcessWeapons, reinterpret_cast<void*>(&VehicleMethod<kWeapons, void>)},
    {game::kGetPlaneOrdnanceRateOfFire,
     reinterpret_cast<void*>(&VehicleMethod<kOrdnanceRate, uint32_t, uint32_t>)},
    {game::kSetDriver, reinterpret_cast<void*>(&VehicleMethod<kSetDriver, void, void*>)},
    {game::kRemoveDriver, reinterpret_cast<void*>(&VehicleMethod<kRemoveDriver, void, uint32_t>)},
    {game::kGetPlaneGunsPosition,
     reinterpret_cast<void*>(&VehicleMethod<kGunsPosition, void*, void*, uint32_t>)},
    {game::kGetPlaneOrdnancePosition,
     reinterpret_cast<void*>(&VehicleMethod<kOrdnancePosition, void*, void*, uint32_t>)},
    {game::kSelectPlaneWeapon,
     reinterpret_cast<void*>(&VehicleMethod<kSelectWeapon, void, uint32_t, uint32_t>)},
    {game::kFireUnguidedMissile,
     reinterpret_cast<void*>(&VehicleMethod<kFireMissile, void, uint32_t, uint32_t>)},
    {game::kGetPlaneWeaponFiringStatus,
     reinterpret_cast<void*>(&VehicleMethod<kFiringStatus, void, void*, void*>)},
    {game::kGetTowBarPos, reinterpret_cast<void*>(&TowBarHook)},
    {game::kGetTowHitchPos, reinterpret_cast<void*>(&TowHitchHook)},
    {game::kAudioInitialise, reinterpret_cast<void*>(&AudioInitialiseHook)},
    {game::kAudioProcessAircraft, reinterpret_cast<void*>(&AircraftAudioHook)},
    {game::kAddPoliceCarOccupants,
     reinterpret_cast<void*>(&VehicleFunction<kPoliceOccupants, void, uint32_t>)},
    {game::kGenerateRoadBlockPedsForCar,
     reinterpret_cast<void*>(&VehicleFunction<kRoadBlockPeds, void, uint32_t, uint32_t>)},
    {game::kAddPedInCar,
     reinterpret_cast<void*>(&VehicleFunction<kPedInCar, void*, uint32_t, uint32_t, uint32_t,
                                              uint32_t, uint32_t>)},
};
static_assert(std::size(kHooks) == kHookCount);

// The vanilla vehicle a new vehicle's basedOn chain ends at, or -1.
int32_t VanillaParent(const registry::Content& content, const registry::Asset& asset) {
    const registry::Asset* current = &asset;
    for (size_t depth = 0; depth < content.assets.Assets().size(); ++depth) {
        const int32_t parent = current->parentId;
        const registry::Asset* next = content.assets.FindById(parent);
        if (parent < 0 || (next && next->type != registry::AssetType::kVehicle)) {
            return -1;
        }
        if (!next || !next->newId) {
            return parent >= kFirstVehicle && parent <= kLastVanillaVehicle ? parent : -1;
        }
        current = next;
    }
    return -1;
}

void RegisterSpecialFeatures(int32_t modelId, int32_t parent) {
    using RegisterFunction = int32_t(__cdecl*)(int32_t, const char*);
    const HMODULE silentPatch = GetModuleHandleA(game::kSilentPatchModule);
    const auto registerFeature = silentPatch ? reinterpret_cast<RegisterFunction>(GetProcAddress(
                                                   silentPatch,
                                                   game::kRegisterSpecialVehicleFeature))
                                             : nullptr;
    if (!registerFeature) {
        return;
    }
    for (const game::SpecialFeature& feature : game::kStockSpecialFeatures) {
        if (feature.model == parent) {
            const int32_t cookie = registerFeature(modelId, feature.name);
            core::Log("vehicle: model %d: SilentPatch feature %s %s", modelId, feature.name,
                      cookie >= 0 ? "registered" : "refused");
        }
    }
}

}  // namespace

bool CreateParentBehaviourHooks() {
    size_t created = 0;
    for (; created < kHookCount; ++created) {
        if (!core::CreatePatternHook(kHooks[created].site, kHooks[created].detour,
                                     &g_originals[created])) {
            break;
        }
    }
    if (created != kHookCount || !VerifySwitchSites()) {
        for (size_t i = 0; i < created; ++i) {
            core::RemovePatternHook(kHooks[i].site);
        }
        core::Log("vehicle: parent behaviour hooks not installed; new vehicles behave as "
                  "their own models");
        return false;
    }
    return true;
}

void AdoptParentBehaviour(const registry::Content& content) {
    if (!g_originals[kHookCount - 1]) {
        return;
    }
    std::vector<int16_t> parents(kModelCount, -1);
    size_t count = 0;
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (asset.type != registry::AssetType::kVehicle || !asset.newId || asset.ids.empty() ||
            asset.parentId < 0) {
            continue;
        }
        const int32_t parent = VanillaParent(content, asset);
        if (parent < 0) {
            core::Log("vehicle: %s: basedOn %s leads to no vanilla vehicle; it behaves as its "
                      "own model", asset.path.c_str(), asset.basedOn.c_str());
            continue;
        }
        parents[static_cast<size_t>(asset.Id())] = static_cast<int16_t>(parent);
        ++count;
        core::Log("vehicle: %s: behaves as model %d", asset.path.c_str(), parent);
        RegisterSpecialFeatures(asset.Id(), parent);
    }
    if (count != 0 && PatchSwitchSites(&BehaviourModel)) {
        g_parents = std::move(parents);
    } else if (count != 0) {
        core::Log("vehicle: model switches not patched; new vehicles behave as their own "
                  "models");
    }
}

int32_t BehaviourModel(int32_t modelId) {
    if (modelId < 0 || static_cast<size_t>(modelId) >= g_parents.size()) {
        return modelId;
    }
    const int16_t parent = g_parents[static_cast<size_t>(modelId)];
    return parent >= 0 ? parent : modelId;
}

}  // namespace vehicle
