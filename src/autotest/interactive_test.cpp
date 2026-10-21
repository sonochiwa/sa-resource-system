#include "autotest/interactive_test.h"

#include "autotest/audit_state.h"
#include "autotest/interactive_vehicle.h"
#include "autotest/physical_drive_test.h"
#include "autotest/physical_flight_test.h"
#include "autotest/rail_test.h"
#include "autotest/save_start.h"
#include "autotest/shop_menu_test.h"
#include "autotest/shop_ui_test.h"
#include "autotest/trailer_test.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/audit_addresses.h"
#include "game/debug_addresses.h"
#include "game/frontend.h"
#include "game/game_api.h"
#include "game/test_addresses.h"
#include "game/vehicle_damage_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <initializer_list>

namespace autotest {
namespace {

using GameFunction = void(__cdecl*)();
GameFunction g_pads = nullptr;
GameFunction g_process = nullptr;
uint8_t* g_car = nullptr;
int32_t g_model = -1;
DWORD g_started = 0;
DWORD g_sampled = 0;
bool g_done = false;
// A lost UI session ends normally rather than leaving the owned game running.
constexpr DWORD kMaximumHoldMs = 10 * 60 * 1000;
constexpr DWORD kSampleMs = 1000;
constexpr int32_t kGameStatePlaying = 9;

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

uint8_t* Player() {
    return reinterpret_cast<uint8_t*(__cdecl*)(int32_t)>(game::kFindPlayerPed.address)(-1);
}

bool CarExists() {
    struct Pool {
        uint8_t* objects;
        uint8_t* byteMap;
        int32_t size;
    };
    const auto* pool = *reinterpret_cast<const Pool* const*>(game::kVehiclePool);
    if (!pool || !pool->objects || !pool->byteMap || !g_car) {
        return false;
    }
    const uintptr_t start = reinterpret_cast<uintptr_t>(pool->objects);
    const uintptr_t car = reinterpret_cast<uintptr_t>(g_car);
    if (car < start || (car - start) % game::kVehiclePoolElementSize != 0) {
        return false;
    }
    const size_t index = (car - start) / game::kVehiclePoolElementSize;
    return pool->size > 0 && index < static_cast<size_t>(pool->size) &&
           (pool->byteMap[index] & 0x80) == 0 &&
           Field<int16_t>(g_car, game::kEntityModelIndex) == g_model;
}

void Reject(const char* reason) {
    if (!g_done) {
        g_done = true;
        core::Log("interactive test: FAILED %s", reason);
        game::RequestQuit();
    }
}

bool Start() {
    if (!BeginAuditState()) {
        return false;
    }
    g_car = SpawnInteractiveVehicle(g_model);
    uint8_t* player = Player();
    if (!CarExists() || !player) {
        return false;
    }
    Field<uint8_t>(g_car, game::kVehicleCreatedBy) = game::kMissionVehicle;
    using Enter = bool(__cdecl*)(void*, void*, int32_t, bool);
    if (!reinterpret_cast<Enter>(game::kSetPedInCarDirect.address)(player, g_car, 0, true) ||
        Field<void*>(g_car, game::kVehicleDriver) != player) {
        return false;
    }
    Field<uint8_t>(g_car, game::kEntityStatusByte) &= game::kEntityStatusKeep;
    Field<uint8_t>(g_car, game::kVehicleEngineByte) |= game::kVehicleEngineBit;
    g_started = GetTickCount();
    core::Log("interactive test: READY model %d; native controls; no automatic purchase, "
              "damage, repair, velocity or save writes", g_model);
    if (!BeginTrailerTest(g_car)) {
        return false;
    }
    BeginPhysicalDriveTest(g_car);
    return BeginPhysicalFlightTest(g_car);
}

void Sample() {
    const DWORD now = GetTickCount();
    if (now - g_sampled < kSampleMs) {
        return;
    }
    g_sampled = now;
    const auto* matrix = Field<const uint8_t*>(g_car, game::kPlaceableMatrix);
    const auto& speed = Field<float[3]>(g_car, game::kPhysicalMoveSpeed);
    const float health = Field<float>(g_car, game::kAuditCarHealth);
    if (!matrix || !std::isfinite(health)) {
        Reject("invalid vehicle state");
        return;
    }
    const auto* position = reinterpret_cast<const float*>(matrix + game::kMatrixPosition);
    const int32_t bonnet = InteractiveBonnetStatus(g_car);
    core::Log("interactive test: sample model %d position %.4f %.4f %.4f health %.4f "
              "speed %.4f %.4f %.4f gas %.4f bonnet %d player-driver %u",
              Field<int16_t>(g_car, game::kEntityModelIndex), position[0], position[1], position[2],
              health, speed[0], speed[1], speed[2], InteractiveThrottle(g_car),
              bonnet, Field<void*>(g_car, game::kVehicleDriver) == Player() ? 1u : 0u);
    LogAuditPlayer();
    LogShopUiTest(g_car);
}

void __cdecl UpdatePads() {
    if (g_started && GetTickCount() - g_started >= kMaximumHoldMs) {
        Reject("interactive observation timed out");
    }
    if (DriveSaveStart(g_pads)) {
        return;
    }
    if (!g_started) {
        game::SkipToNewGame();
    }
    g_pads();
    if (g_started && !g_done) {
        DrivePhysicalTestPad();
        DrivePhysicalFlightPad();
        DriveShopMenuTestPad();
    }
}

void __cdecl GameProcess() {
    g_process();
    if (g_done || game::GameState() != kGameStatePlaying || !SaveStartReady()) {
        return;
    }
    if (!g_started && !Start()) {
        Reject("scene preparation failed");
        return;
    }
    if (!CarExists() || !AuditPlayerValid()) {
        Reject("car removed or player invalid");
        return;
    }
    Sample();
    RunShopMenuTest(g_car);
    RunRailTest(g_car);
    RunTrailerTest(g_car);
    RunPhysicalDriveTest(g_car);
    RunPhysicalFlightTest(g_car);
}

}  // namespace

bool CreateInteractiveTestHooks() {
    wchar_t value[4] = {};
    const DWORD size = GetEnvironmentVariableW(L"RESOURCESYSTEM_INTERACTIVE_TEST", value, 4);
    if (size == 0) {
        return false;
    }
    wchar_t seed[4] = {};
    if (size != 1 || value[0] != L'1' ||
        GetEnvironmentVariableW(L"RESOURCESYSTEM_AUTOTEST_SEED_SLOT", seed, 4) != 1 ||
        seed[0] < L'1' || seed[0] > L'8') {
        core::Log("interactive test: flag 1 and a seed slot 1-8 required; not started");
        return false;
    }
    for (const core::PatternSite* site :
         {&game::kVehicleCheat, &game::kFindPlayerPed, &game::kSetPedInCarDirect,
          &game::kDamageGetDoor}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    if (!PrepareInteractiveVehicle() || !PreparePhysicalDriveTest() || !PrepareTrailerTest() ||
        !PrepareRailTest() ||
        !PreparePhysicalFlightTest() || !PrepareSaveStart() ||
        !PrepareAuditState() ||
        !game::VerifyAutotestSites() ||
        !core::CreateHook(game::kUpdatePads, reinterpret_cast<void*>(&UpdatePads),
                          reinterpret_cast<void**>(&g_pads), true)) {
        return false;
    }
    if (!core::CreateHook(game::kGameProcess, reinterpret_cast<void*>(&GameProcess),
                          reinterpret_cast<void**>(&g_process))) {
        core::RemoveHook(game::kUpdatePads);
        return false;
    }
    core::Log("interactive test: installed; bounded hold for native UI and impact checks");
    return true;
}

}  // namespace autotest
