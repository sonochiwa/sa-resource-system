#include "autotest/vehicle_damage_test.h"

#include "autotest/screenshot.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/audit_addresses.h"
#include "game/game_api.h"
#include "game/render_test_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_damage_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <windows.h>

#include <cstring>
#include <initializer_list>
#include <string>

namespace autotest {
namespace {

struct Counts {
    unsigned intact = 0, damaged = 0, visibleIntact = 0, visibleDamaged = 0;
};

bool g_enabled = false;
uint8_t* g_vehicle = nullptr;
DWORD g_since = 0;
int g_stage = 0;
bool g_failed = false;
std::wstring g_shots;
constexpr const char* kStages[] = {"intact", "damaged", "missing", "repaired"};

DWORD Now() {
    return *reinterpret_cast<const uint32_t*>(game::kGameTime);
}

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

game::RpAtomic* CountAtomic(game::RpAtomic* atomic, void* data) {
    const auto* frame = static_cast<game::RwFrame*>(atomic->object.parent);
    if (!frame || std::strncmp(game::FrameName(frame), "bonnet", 6) != 0) {
        return atomic;
    }
    auto& counts = *static_cast<Counts*>(data);
    const auto flags = game::AtomicVisibilityFlags(atomic);
    const bool visible = (atomic->object.flags & game::kDamageRender) != 0;
    if (flags & game::kDamageIntactAtomic) {
        ++counts.intact;
        counts.visibleIntact += visible;
    }
    if (flags & game::kDamageBrokenAtomic) {
        ++counts.damaged;
        counts.visibleDamaged += visible;
    }
    core::Log("vehicle damage: bonnet atomic %s vertices %d flags %u vis %u",
              game::FrameName(frame), atomic->geometry ? atomic->geometry->numVertices : -1,
              atomic->object.flags, flags);
    return atomic;
}

void Camera() {
    auto* matrix = Field<game::RwMatrix*>(g_vehicle, game::kPlaceableMatrix);
    if (!matrix) {
        g_failed = true;
        return;
    }
    auto target = matrix->pos;
    target.z += 0.6f;
    const game::RwV3d source = {target.x + 4.0f, target.y + 5.0f, target.z + 3.0f};
    const game::RwV3d up = {0, 0, 1};
    using Fixed = void(__thiscall*)(void*, const game::RwV3d&, const game::RwV3d&);
    using Control = void(__thiscall*)(void*, const game::RwV3d&, int32_t, int32_t);
    auto* camera = reinterpret_cast<void*>(game::kTheCamera);
    reinterpret_cast<Fixed>(game::kSetCamPositionForFixedMode.address)(camera, source, up);
    reinterpret_cast<Control>(game::kTakeControlNoEntity.address)(
        camera, target, game::kSwitchJumpCut, game::kCameraOwnerScript);
}

void ApplyStage() {
    if (g_stage == 0 || g_stage == 3) {
        reinterpret_cast<void(__thiscall*)(void*)>(game::kAuditFixCar.address)(g_vehicle);
    } else {
        using Set = void(__thiscall*)(void*, int32_t, int32_t);
        using Damage = void(__thiscall*)(void*, int32_t, bool);
        reinterpret_cast<Set>(game::kDamageSetDoor.address)(
            g_vehicle + game::kDamageManager, game::kDamageBonnet, g_stage == 1 ? 2 : 4);
        // Native visibility transitions are tested without spawning debris.
        reinterpret_cast<Damage>(game::kDamageApplyDoor.address)(
            g_vehicle, game::kDamageBonnet, true);
    }
    g_since = Now();
}

void AssessStage() {
    auto* clump = Field<game::RpClump*>(g_vehicle, game::kEntityRwObject);
    Counts counts;
    using Callback = game::RpAtomic*(__cdecl*)(game::RpAtomic*, void*);
    using Each = game::RpClump*(__cdecl*)(game::RpClump*, Callback, void*);
    if (clump) {
        reinterpret_cast<Each>(game::kRpClumpForAllAtomics.address)(clump, CountAtomic, &counts);
    }
    using Get = int32_t(__thiscall*)(void*, int32_t);
    const auto status = reinterpret_cast<Get>(game::kDamageGetDoor.address)(
        g_vehicle + game::kDamageManager, game::kDamageBonnet);
    const bool intact = g_stage == 0 || g_stage == 3;
    const bool ok = counts.intact == 1 && counts.damaged == 1 &&
                    counts.visibleIntact == (intact ? 1u : 0u) &&
                    counts.visibleDamaged == (g_stage == 1 ? 1u : 0u) &&
                    status == (intact ? 0 : g_stage == 1 ? 2 : 4);
    core::Log("vehicle damage: %s %s state %d total %u/%u visible %u/%u",
              kStages[g_stage], ok ? "PASS" : "FAILED", status, counts.intact,
              counts.damaged, counts.visibleIntact, counts.visibleDamaged);
    g_failed = g_failed || !ok;
    if (!g_shots.empty()) {
        g_failed = !SaveBackBuffer(g_shots + L"/" + std::to_wstring(g_stage) + L".png") ||
                   g_failed;
    }
}

}  // namespace

bool PrepareVehicleDamageTest() {
    wchar_t enabled[8] = {};
    const auto length = GetEnvironmentVariableW(L"RESOURCESYSTEM_VEHICLE_DAMAGE_TEST", enabled,
                                                8);
    if (!length) {
        return true;
    }
    if (length != 1 || enabled[0] != L'1') {
        return false;
    }
    wchar_t shots[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"RESOURCESYSTEM_VEHICLE_SHOTS", shots, MAX_PATH) >= MAX_PATH) {
        return false;
    }
    g_shots = shots;
    for (const auto* site : {&game::kDamageSetDoor, &game::kDamageGetDoor,
             &game::kDamageApplyDoor, &game::kAuditFixCar, &game::kRpClumpForAllAtomics,
             &game::kSetCamPositionForFixedMode, &game::kTakeControlNoEntity,
             &game::kDamageRestoreCamera}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    g_enabled = true;
    return true;
}

bool BeginVehicleDamageTest(uint8_t* vehicle) {
    if (!g_enabled) {
        return false;
    }
    if (!vehicle || Field<int16_t>(vehicle, game::kEntityModelIndex) != 562) {
        core::Log("vehicle damage: FAILED expected test Elegy");
        return false;
    }
    g_vehicle = vehicle;
    g_stage = 0;
    g_failed = false;
    ApplyStage();
    return true;
}

bool RunVehicleDamageTest() {
    Camera();
    if (Now() - g_since < 2000) {
        return false;
    }
    AssessStage();
    if (++g_stage == 4) {
        reinterpret_cast<void(__thiscall*)(void*)>(game::kDamageRestoreCamera.address)(
            reinterpret_cast<void*>(game::kTheCamera));
        core::Log("vehicle damage: all stages %s", g_failed ? "FAILED" : "PASS");
        return true;
    }
    ApplyStage();
    return false;
}

}  // namespace autotest
