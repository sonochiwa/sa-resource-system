#include "limits/handling_table.h"

#include "core/code_patch.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/game_api.h"
#include "game/handling_addresses.h"

#include <array>
#include <cstring>
#include <iterator>

namespace limits {
namespace {

constexpr int32_t kSetCount = game::kHandlingIdLimit - game::kVehicleHandlingCount;
constexpr uint8_t kCall = 0xE8;
constexpr uint8_t kNop = 0x90;
constexpr size_t kCallSize = 5;

using PointerFunction = void*(__fastcall*)(void*, void*, uint32_t);
using GarageFunction = bool(__fastcall*)(void*, void*, uint8_t*);

std::array<HandlingSet, kSetCount> g_sets = {};
int32_t g_setCount = 0;
bool g_hooked = false;
bool g_active = false;
PointerFunction g_getFlying = nullptr;
PointerFunction g_getBoat = nullptr;
GarageFunction g_garageAdmits = nullptr;

// The set of an added ID; the game reaches it only once the sites are patched.
const HandlingSet* StoredSet(uint32_t handlingId) {
    const int32_t index = static_cast<int32_t>(handlingId) - game::kVehicleHandlingCount;
    return index >= 0 && index < g_setCount ? &g_sets[static_cast<size_t>(index)]
                                                         : nullptr;
}

const HandlingSet* AddedSet(uint32_t handlingId) {
    return g_active ? StoredSet(handlingId) : nullptr;
}

// The value imul r,r,0E0h leaves: the record's offset from the vanilla array.
uint32_t __cdecl HandlingOffset(uint32_t handlingId) {
    if (const HandlingSet* set = AddedSet(handlingId)) {
        return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&set->car) -
                                     game::kVehicleHandling);
    }
    return handlingId * sizeof(game::HandlingRecord);
}

// The value add r,0C3491Ch leaves after shl r,6: the bike record's address.
// The vanilla sum is in m_aBikeHandling only for IDs 162-174; an added ID
// always gets its set's record, which the registry gives every bike, BMX and
// quad (registry/handling_plan.h), the only vehicles that come here.
uint32_t __cdecl BikeAddress(uint32_t scaledId) {
    if (const HandlingSet* set = AddedSet(scaledId >> game::kBikeIndexShift)) {
        return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&set->bike));
    }
    return static_cast<uint32_t>(scaledId + game::kBikeIndexBase);
}

// Each stub replaces one instruction; every register other than its result
// and the flags are kept.
__declspec(naked) void OffsetEax() {
    __asm {
        pushfd
        push ecx
        push edx
        push eax
        call HandlingOffset
        add esp, 4
        pop edx
        pop ecx
        popfd
        ret
    }
}

__declspec(naked) void OffsetEcx() {
    __asm {
        pushfd
        push eax
        push edx
        push ecx
        call HandlingOffset
        add esp, 4
        mov ecx, eax
        pop edx
        pop eax
        popfd
        ret
    }
}

__declspec(naked) void OffsetEdx() {
    __asm {
        pushfd
        push eax
        push ecx
        push edx
        call HandlingOffset
        add esp, 4
        mov edx, eax
        pop ecx
        pop eax
        popfd
        ret
    }
}

__declspec(naked) void OffsetEdi() {
    __asm {
        pushfd
        push eax
        push ecx
        push edx
        push edi
        call HandlingOffset
        add esp, 4
        mov edi, eax
        pop edx
        pop ecx
        pop eax
        popfd
        ret
    }
}

__declspec(naked) void BikeEax() {
    __asm {
        pushfd
        push ecx
        push edx
        push eax
        call BikeAddress
        add esp, 4
        pop edx
        pop ecx
        popfd
        ret
    }
}

__declspec(naked) void BikeEcx() {
    __asm {
        pushfd
        push eax
        push edx
        push ecx
        call BikeAddress
        add esp, 4
        mov ecx, eax
        pop edx
        pop eax
        popfd
        ret
    }
}

void* StubFor(game::Register reg, bool bike) {
    switch (reg) {
    case game::Register::kEax:
        return bike ? reinterpret_cast<void*>(&BikeEax) : reinterpret_cast<void*>(&OffsetEax);
    case game::Register::kEcx:
        return bike ? reinterpret_cast<void*>(&BikeEcx) : reinterpret_cast<void*>(&OffsetEcx);
    case game::Register::kEdx:
        return reinterpret_cast<void*>(&OffsetEdx);
    case game::Register::kEdi:
        return reinterpret_cast<void*>(&OffsetEdi);
    }
    return nullptr;
}

bool PatchSite(const game::HandlingIndexSite& index, bool bike) {
    const core::CodeSite& site = index.site;
    uint8_t code[8];
    const auto target = reinterpret_cast<uintptr_t>(StubFor(index.reg, bike));
    const int32_t relative = static_cast<int32_t>(target - (site.address + kCallSize));
    code[0] = kCall;
    std::memcpy(code + 1, &relative, sizeof(relative));
    std::memset(code + kCallSize, kNop, sizeof(code) - kCallSize);
    return core::PatchCode(site, 0, code, site.size);
}

void* __fastcall GetFlyingHook(void* manager, void* edx, uint32_t handlingId) {
    const HandlingSet* set = AddedSet(handlingId & 0xFF);
    if (set && set->hasFlying) {
        return const_cast<game::FlyingHandlingRecord*>(&set->flying);
    }
    return g_getFlying(manager, edx, handlingId);
}

void* __fastcall GetBoatHook(void* manager, void* edx, uint32_t handlingId) {
    const HandlingSet* set = AddedSet(handlingId & 0xFF);
    if (set && set->hasBoat) {
        return const_cast<game::BoatHandlingRecord*>(&set->boat);
    }
    return g_getBoat(manager, edx, handlingId);
}

// The relocated body reads the vehicle record by the model's handling ID;
// for an added ID the same test runs here.
bool __fastcall GarageAdmitsHook(void* garage, void* edx, uint8_t* vehicle) {
    void* modelInfo = vehicle ? game::ModelInfo(*reinterpret_cast<int16_t*>(vehicle + 0x22))
                              : nullptr;
    const HandlingSet* set =
        modelInfo ? AddedSet(static_cast<uint8_t*>(modelInfo)[game::kModelInfoHandlingId])
                  : nullptr;
    if (!set) {
        return g_garageAdmits(garage, edx, vehicle);
    }
    const uint32_t flags = set->car.handlingFlags;
    switch (static_cast<uint8_t*>(garage)[game::kGarageType]) {
    case game::kGarageLowRiders:
        return (flags & game::kHandlingLowRider) != 0;
    case game::kGarageStreetRacers:
        return (flags & game::kHandlingStreetRacer) != 0;
    case game::kGarageOtherCars:
        return (flags & (game::kHandlingLowRider | game::kHandlingStreetRacer)) == 0;
    default:
        return false;
    }
}

void RemoveHooks() {
    core::RemovePatternHook(game::kGetFlyingPointer);
    core::RemovePatternHook(game::kGetBoatPointer);
    core::RemovePatternHook(game::kModGarageAdmits);
}

}  // namespace

bool CreateHandlingHooks() {
    for (const game::HandlingIndexSite& index : game::kHandlingIndexSites) {
        if (!core::VerifySite(index.site)) {
            core::Log("limits: handling sites left alone; new vehicles use handling.cfg lines");
            return false;
        }
    }
    for (const game::HandlingIndexSite& index : game::kBikeIndexSites) {
        if (!core::VerifySite(index.site)) {
            core::Log("limits: handling sites left alone; new vehicles use handling.cfg lines");
            return false;
        }
    }
    const bool hooked =
        core::CreatePatternHook(game::kGetFlyingPointer, reinterpret_cast<void*>(&GetFlyingHook),
                                reinterpret_cast<void**>(&g_getFlying)) &&
        core::CreatePatternHook(game::kGetBoatPointer, reinterpret_cast<void*>(&GetBoatHook),
                                reinterpret_cast<void**>(&g_getBoat)) &&
        core::CreatePatternHook(game::kModGarageAdmits,
                                reinterpret_cast<void*>(&GarageAdmitsHook),
                                reinterpret_cast<void**>(&g_garageAdmits));
    if (!hooked) {
        RemoveHooks();
        core::Log("limits: handling hooks not installed; new vehicles use handling.cfg lines");
        return false;
    }
    g_hooked = true;
    return true;
}

int32_t AddHandlingSet(const HandlingSet& set) {
    if (!g_hooked || g_active || g_setCount == kSetCount) {
        return -1;
    }
    const int32_t handlingId = game::kVehicleHandlingCount + g_setCount;
    HandlingSet& stored = g_sets[static_cast<size_t>(g_setCount++)];
    stored = set;
    stored.car.id = handlingId;
    stored.bike.id = handlingId;
    stored.flying.id = handlingId;
    stored.boat.id = handlingId;
    return handlingId;
}

bool ActivateHandlingSets() {
    if (g_setCount == 0) {
        return true;
    }
    bool patched = true;
    for (const game::HandlingIndexSite& index : game::kHandlingIndexSites) {
        patched = PatchSite(index, false) && patched;
    }
    for (const game::HandlingIndexSite& index : game::kBikeIndexSites) {
        patched = PatchSite(index, true) && patched;
    }
    g_active = patched;
    core::Log("limits: %d handling records in plugin memory (IDs %d-%d)%s", g_setCount,
              game::kVehicleHandlingCount, game::kVehicleHandlingCount + g_setCount - 1,
              patched ? "" : "; a site could not be patched, the records are unused");
    return patched;
}

const game::HandlingRecord* CarHandling(int32_t handlingId) {
    if (handlingId >= 0 && handlingId < game::kVehicleHandlingCount) {
        return reinterpret_cast<const game::HandlingRecord*>(game::kVehicleHandling) + handlingId;
    }
    const HandlingSet* set = StoredSet(static_cast<uint32_t>(handlingId));
    return set ? &set->car : nullptr;
}

const game::BikeHandlingRecord* BikeHandling(int32_t handlingId) {
    if (handlingId >= game::kFirstBikeHandling && handlingId <= game::kLastBikeHandling) {
        return reinterpret_cast<const game::BikeHandlingRecord*>(game::kBikeHandling) +
               (handlingId - game::kFirstBikeHandling);
    }
    const HandlingSet* set = StoredSet(static_cast<uint32_t>(handlingId));
    return set && set->hasBike ? &set->bike : nullptr;
}

const game::FlyingHandlingRecord* FlyingHandling(int32_t handlingId) {
    if (handlingId >= game::kFirstFlyingHandling && handlingId <= game::kLastFlyingHandling) {
        return reinterpret_cast<const game::FlyingHandlingRecord*>(game::kFlyingHandling) +
               (handlingId - game::kFirstFlyingHandling);
    }
    const HandlingSet* set = StoredSet(static_cast<uint32_t>(handlingId));
    return set && set->hasFlying ? &set->flying : nullptr;
}

const game::BoatHandlingRecord* BoatHandling(int32_t handlingId) {
    if (handlingId >= game::kFirstBoatHandling && handlingId <= game::kLastBoatHandling) {
        return reinterpret_cast<const game::BoatHandlingRecord*>(game::kBoatHandling) +
               (handlingId - game::kFirstBoatHandling);
    }
    const HandlingSet* set = StoredSet(static_cast<uint32_t>(handlingId));
    return set && set->hasBoat ? &set->boat : nullptr;
}

bool ReplaceVanillaHandling(int32_t handlingId, const HandlingSet& set) {
    if (handlingId < 0 || handlingId >= game::kVehicleHandlingCount ||
        (set.hasBike && !BikeHandling(handlingId)) ||
        (set.hasFlying && !FlyingHandling(handlingId)) ||
        (set.hasBoat && !BoatHandling(handlingId))) {
        return false;
    }
    reinterpret_cast<game::HandlingRecord*>(game::kVehicleHandling)[handlingId] = set.car;
    if (set.hasBike) {
        reinterpret_cast<game::BikeHandlingRecord*>(
            game::kBikeHandling)[handlingId - game::kFirstBikeHandling] = set.bike;
    }
    if (set.hasFlying) {
        reinterpret_cast<game::FlyingHandlingRecord*>(
            game::kFlyingHandling)[handlingId - game::kFirstFlyingHandling] = set.flying;
    }
    if (set.hasBoat) {
        reinterpret_cast<game::BoatHandlingRecord*>(
            game::kBoatHandling)[handlingId - game::kFirstBoatHandling] = set.boat;
    }
    return true;
}

}  // namespace limits
