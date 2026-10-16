#include "autotest/new_vehicle_test.h"

#include "autotest/siren_test.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/game_api.h"
#include "game/handling_addresses.h"
#include "game/parent_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"
#include "limits/handling_table.h"
#include "limits/new_handling.h"
#include "registry/content_scan.h"
#include "vehicle/parent_behaviour.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace autotest {
namespace {

// The parent first, then its clone.
constexpr const char* kPoliceCars[] = {"vehicles/copcarla", "vehicles/testcop"};
constexpr const char* kBoatClone = "vehicles/testboat";
constexpr const char* kPlaneClone = "vehicles/testplane";
constexpr const char* kPlaneParent = "vehicles/rustler";

// Frames of the police part; the boat part starts after the content test
// saved.
constexpr int32_t kSpawnFrame = 90;
constexpr int32_t kSirenFrame = 100;
constexpr int32_t kBoatFrame = 170;
// Metres the parent moves aside from the spot the cheat spawner reuses.
constexpr float kParentAside = 6.0f;
constexpr uint32_t kMeasureMilliseconds = 6000;
constexpr uint32_t kLogMilliseconds = 1000;

// Ocean south of Santa Maria Beach; the first point with water is used.
constexpr float kWaterCandidates[][2] = {{350.0f, -2150.0f}, {150.0f, -2250.0f},
                                         {-150.0f, -2400.0f}};
constexpr float kPlaneHeight = 150.0f;
// 1.0 is 50 m/s (game speed units are 50 m/s).
constexpr float kPlaneSpeed = 1.0f;
// Stick units per unit of sink speed and per metre below the start height.
constexpr float kSinkGain = 600.0f;
constexpr float kHeightGain = 8.0f;
constexpr float kStickLimit = 127.0f;
constexpr float kFloatTolerance = 2.5f;
constexpr float kAllowedDrop = 60.0f;
// CPlane::ProcessControlInputs makes a held accelerate button 1.
constexpr float kFullThrottle = 0.99f;
constexpr int16_t kButtonDown = 255;

struct Vector {
    float x, y, z;
};

using VehicleCheatFunction = uint8_t*(__cdecl*)(int32_t);
using PlayerPedFunction = uint8_t*(__cdecl*)(int32_t);
using TeleportFunction = void(__thiscall*)(void*, Vector, bool);
using FlagFunction = bool(__thiscall*)(void*);
using PedInCarFunction = void(__cdecl*)(void*, void*, int32_t, bool);
using WaterLevelFunction = bool(__cdecl*)(Vector, float*, float*, float*);
using LoadSceneFunction = void(__cdecl*)(const Vector*);

enum class Phase { kPolice, kBoat, kBoatDrive, kPlane, kDone };

Phase g_phase = Phase::kPolice;
uint8_t* g_police[2] = {};
bool g_sirenTest = false;
bool g_policeChecked = false;
uint8_t* g_boat = nullptr;
uint8_t* g_plane = nullptr;
const char* g_planePath = kPlaneClone;
Vector g_water = {};
uint32_t g_start = 0;
uint32_t g_lastLog = 0;
float g_lowest = 0.0f;
// The lowest throttle input the plane read from the pad after its first second.
float g_throttle = 0.0f;
int g_rewarps = 0;
float g_startHeight = 0.0f;
Vector g_boatStart = {};
float g_boatThrottle = 1.0f;

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

uint32_t Now() {
    return At<uint32_t>(game::kGameTime);
}

int32_t AssetId(const char* path) {
    const registry::Content* content = registry::ActiveContent();
    const registry::Asset* asset = content ? content->assets.FindByPath(path) : nullptr;
    return asset ? asset->Id() : -1;
}

uint8_t* Spawn(const char* path) {
    const int32_t id = AssetId(path);
    uint8_t* vehicle =
        id >= 0 ? reinterpret_cast<VehicleCheatFunction>(game::kVehicleCheat.address)(id)
                : nullptr;
    if (vehicle) {
        Field<uint8_t>(vehicle, game::kVehicleCreatedBy) = game::kMissionVehicle;
    }
    core::Log("new vehicle test: spawn %s (model %d): %s", path, id,
              vehicle ? "created" : "FAILED");
    return vehicle;
}

Vector& Position(void* entity) {
    return *reinterpret_cast<Vector*>(Field<uint8_t*>(entity, game::kPlaceableMatrix) +
                                      game::kMatrixPosition);
}

void Teleport(void* entity, const Vector& position) {
    const auto* vtable = Field<const uintptr_t*>(entity, 0);
    reinterpret_cast<TeleportFunction>(vtable[game::kEntityTeleportSlot])(entity, position,
                                                                          false);
}

uint8_t* Player() {
    return reinterpret_cast<PlayerPedFunction>(game::kFindPlayerPed.address)(-1);
}

bool Flag(const core::PatternSite& site, void* vehicle) {
    return reinterpret_cast<FlagFunction>(site.address)(vehicle);
}

void LogHandling(const char* path, uint8_t* vehicle) {
    const int16_t model = Field<int16_t>(vehicle, game::kEntityModelIndex);
    const int32_t handlingId = limits::ModelHandlingId(model);
    const auto* record = Field<const game::HandlingRecord*>(vehicle, game::kVehicleHandlingData);
    core::Log("new vehicle test: %s: handling ID %d, record %p (%s), record ID %d, mass %.1f "
              "(vehicle %.1f), turn mass %.1f, top speed %.4f, traction %.3f, behaves as %d",
              path, handlingId, static_cast<const void*>(record),
              record == limits::CarHandling(handlingId) ? "the model's" : "OTHER",
              record->id, record->mass, Field<float>(vehicle, game::kPhysicalMass),
              record->turnMass, record->maxVelocity, record->tractionMultiplier,
              vehicle::BehaviourModel(model));
}

void CheckPolice() {
    for (size_t i = 0; i < std::size(g_police); ++i) {
        uint8_t* vehicle = g_police[i];
        if (!vehicle) {
            continue;
        }
        core::Log("new vehicle test: %s: law enforcement %d, siren %d, siren flag %d",
                  kPoliceCars[i], Flag(game::kIsLawEnforcementVehicle, vehicle),
                  Flag(game::kUsesSiren, vehicle),
                  (Field<uint8_t>(vehicle, game::kVehicleSirenByte) & game::kVehicleSirenBit) != 0);
        LogHandling(kPoliceCars[i], vehicle);
    }
}

void RunPolice(int32_t frame) {
    if (frame == kSpawnFrame) {
        // The cheat spawner clears the spot it uses; the parent moves aside.
        g_police[0] = Spawn(kPoliceCars[0]);
        if (g_police[0]) {
            Vector aside = Position(g_police[0]);
            aside.x += kParentAside;
            Teleport(g_police[0], aside);
        }
        g_police[1] = Spawn(kPoliceCars[1]);
    } else if (frame == kSirenFrame && g_sirenTest) {
        StartSirenTest(g_police[0], kPoliceCars[0], g_police[1], kPoliceCars[1]);
    } else if (frame > kSirenFrame && !g_policeChecked && (!g_sirenTest || RunSirenTest(frame))) {
        g_policeChecked = true;
        CheckPolice();
    } else if (frame >= kBoatFrame && g_policeChecked) {
        g_phase = Phase::kBoat;
    }
}

bool FindWater() {
    const auto level = reinterpret_cast<WaterLevelFunction>(game::kGetWaterLevelNoWaves.address);
    for (const auto& candidate : kWaterCandidates) {
        float height = 0.0f;
        float big = 0.0f;
        float small = 0.0f;
        if (level({candidate[0], candidate[1], 0.0f}, &height, &big, &small)) {
            g_water = {candidate[0], candidate[1], height};
            core::Log("new vehicle test: water at %.1f %.1f, level %.2f", g_water.x, g_water.y,
                      g_water.z);
            return true;
        }
    }
    core::Log("new vehicle test: no water found; boat and plane not tested");
    return false;
}

void StartBoat() {
    if (!FindWater()) {
        g_phase = Phase::kDone;
        return;
    }
    reinterpret_cast<LoadSceneFunction>(game::kLoadScene.address)(&g_water);
    Teleport(Player(), {g_water.x + 8.0f, g_water.y, g_water.z + 1.0f});
    g_boat = Spawn(kBoatClone);
    if (!g_boat) {
        g_phase = Phase::kPlane;
        return;
    }
    Teleport(g_boat, {g_water.x, g_water.y, g_water.z + 1.0f});
    LogHandling(kBoatClone, g_boat);
    g_start = g_lastLog = Now();
}

// Puts the player at the controls again when something took him out of the
// plane (he comes from the water of the boat part, and his swim task can end
// the first warp); returns true when it had to.
bool KeepPlayerAtControls(uint8_t* vehicle) {
    const bool driving = Field<void*>(vehicle, game::kVehicleDriver) == Player();
    if (!driving) {
        reinterpret_cast<PedInCarFunction>(game::kSetPedInCarDirect.address)(Player(), vehicle,
                                                                              0, true);
    }
    Field<uint8_t>(vehicle, game::kEntityStatusByte) &= game::kEntityStatusKeep;
    return !driving;
}

void CheckPlaneGunRegisters(void* vehicle) {
    const uintptr_t getter = game::kGetPlaneNumGuns.address;
    constexpr uint32_t kSentinel = 0x13579BDF;
    uintptr_t returnedEcx = 0;
    uint32_t returnedEdx = 0;
    int32_t guns = 0;
    __asm {
        mov ecx, vehicle
        mov edx, kSentinel
        call getter
        mov returnedEcx, ecx
        mov returnedEdx, edx
        mov guns, eax
    }
    const bool preserved = returnedEcx == reinterpret_cast<uintptr_t>(vehicle) &&
                           returnedEdx == kSentinel;
    core::Log("new vehicle test: %s: plane gun getter %d, ecx/edx %s", g_planePath, guns,
              preserved ? "preserved" : "CHANGED");
}

void StartPlane() {
    g_plane = Spawn(g_planePath);
    if (!g_plane) {
        g_phase = Phase::kDone;
        return;
    }
    Teleport(g_plane, {g_water.x, g_water.y, g_water.z + kPlaneHeight});
    KeepPlayerAtControls(g_plane);
    const Vector forward = *reinterpret_cast<Vector*>(
        Field<uint8_t*>(g_plane, game::kPlaceableMatrix) + game::kMatrixForward);
    Field<Vector>(g_plane, game::kPhysicalMoveSpeed) = {forward.x * kPlaneSpeed,
                                                        forward.y * kPlaneSpeed,
                                                        forward.z * kPlaneSpeed};
    LogHandling(g_planePath, g_plane);
    CheckPlaneGunRegisters(g_plane);
    Field<uint8_t>(g_plane, game::kVehicleEngineByte) |= game::kVehicleEngineBit;
    core::Log("new vehicle test: %s: the player %s its driver", g_planePath,
              Field<void*>(g_plane, game::kVehicleDriver) == Player() ? "is" : "is NOT");
    g_startHeight = g_lowest = Position(g_plane).z;
    g_throttle = 1.0f;
    g_rewarps = 0;
    g_start = g_lastLog = Now();
}

// Logs the vehicle once a second; true when the measurement is over.
bool Measure(const char* path, uint8_t* vehicle) {
    const uint32_t now = Now();
    const Vector& position = Position(vehicle);
    g_lowest = std::min(g_lowest, position.z);
    if (now - g_lastLog >= kLogMilliseconds) {
        const Vector& speed = Field<Vector>(vehicle, game::kPhysicalMoveSpeed);
        core::Log("new vehicle test: %s at %.1f %.1f %.2f, speed %.3f, gas %.2f, status %d",
                  path, position.x, position.y, position.z,
                  std::sqrt(speed.x * speed.x + speed.y * speed.y + speed.z * speed.z),
                  Field<float>(vehicle, game::kVehicleGasPedal),
                  Field<uint8_t>(vehicle, game::kEntityStatusByte) >> 3);
        if (vehicle == g_plane) {
            core::Log("new vehicle test: %s: throttle %.2f, pitch %.2f, propeller %.2f", path,
                      Field<float>(vehicle, game::kPlaneThrottle),
                      Field<float>(vehicle, game::kPlanePitchInput),
                      Field<float>(vehicle, game::kPlanePropSpeed));
        }
        g_lastLog = now;
    }
    return now - g_start >= kMeasureMilliseconds;
}

void RunBoat() {
    if (!g_boat) {
        StartBoat();
        return;
    }
    if (Measure(kBoatClone, g_boat)) {
        const float z = Position(g_boat).z;
        core::Log("new vehicle test: %s %s (%.2f against water level %.2f)", kBoatClone,
                  std::fabs(z - g_water.z) < kFloatTolerance ? "floats" : "DOES NOT FLOAT", z,
                  g_water.z);
        KeepPlayerAtControls(g_boat);
        Field<uint8_t>(g_boat, game::kVehicleEngineByte) |= game::kVehicleEngineBit;
        g_boatStart = Position(g_boat);
        g_start = g_lastLog = Now();
        g_phase = Phase::kBoatDrive;
    }
}

void RunBoatDrive() {
    KeepPlayerAtControls(g_boat);
    if (Now() - g_start >= kLogMilliseconds) {
        g_boatThrottle = std::min(g_boatThrottle, Field<float>(g_boat, game::kVehicleGasPedal));
    }
    if (!Measure(kBoatClone, g_boat)) {
        return;
    }
    const Vector& position = Position(g_boat);
    const float dx = position.x - g_boatStart.x;
    const float dy = position.y - g_boatStart.y;
    const float distance = std::sqrt(dx * dx + dy * dy);
    core::Log("new vehicle test: %s driven %.1f m, throttle at least %.2f: %s", kBoatClone,
              distance, g_boatThrottle,
              distance > 5.0f && g_boatThrottle >= kFullThrottle ? "drives" : "DOES NOT DRIVE");
    g_phase = Phase::kPlane;
}

void RunPlane() {
    if (!g_plane) {
        StartPlane();
        return;
    }
    g_rewarps += KeepPlayerAtControls(g_plane) ? 1 : 0;
    // The pad reaches the plane once the player sits in it; the first second
    // is left out.
    if (Now() - g_start >= kLogMilliseconds) {
        g_throttle = std::min(g_throttle, Field<float>(g_plane, game::kPlaneThrottle));
    }
    if (Measure(g_planePath, g_plane)) {
        const bool airborne = g_lowest > g_startHeight - kAllowedDrop;
        core::Log("new vehicle test: %s %s (lowest %.1f, started at %.1f), throttle input at "
                  "least %.2f %s, the player put back at the controls %d times",
                  g_planePath, airborne ? "stays airborne" : "DOES NOT STAY AIRBORNE", g_lowest,
                  g_startHeight, g_throttle,
                  g_throttle >= kFullThrottle ? "(held)" : "(NOT HELD)", g_rewarps);
        g_phase = Phase::kDone;
    }
}

}  // namespace

bool PrepareNewVehicleTest() {
    wchar_t parent[2] = {};
    const DWORD length = GetEnvironmentVariableW(L"RESOURCESYSTEM_CONTENT_PLANE_PARENT", parent,
                                                   static_cast<DWORD>(std::size(parent)));
    if (length != 0 && (length != 1 || parent[0] != L'1')) {
        core::Log("new vehicle test: invalid plane parent control; not started");
        return false;
    }
    g_planePath = length == 1 ? kPlaneParent : kPlaneClone;
    core::Log("new vehicle test: plane probe %s", g_planePath);
    for (const core::PatternSite* site :
         {&game::kSetPedInCarDirect, &game::kGetWaterLevelNoWaves, &game::kLoadScene,
          &game::kFindPlayerPed, &game::kIsLawEnforcementVehicle, &game::kUsesSiren}) {
        if (!core::VerifyPattern(*site)) {
            core::Log("new vehicle test: unexpected code, not started");
            return false;
        }
    }
    g_sirenTest = PrepareSirenTest();
    return true;
}

bool RunNewVehicleTest(int32_t frame) {
    switch (g_phase) {
    case Phase::kPolice:
        RunPolice(frame);
        return false;
    case Phase::kBoat:
        RunBoat();
        return false;
    case Phase::kPlane:
        RunPlane();
        return g_phase == Phase::kDone;
    case Phase::kBoatDrive:
        RunBoatDrive();
        return false;
    case Phase::kDone:
        return true;
    }
    return true;
}

// Full throttle; the stick pulls back (positive Y, nose up) as the plane
// sinks below its start height or loses height, as a pilot holding level
// flight would.
void DriveNewVehiclePad() {
    if (g_phase == Phase::kBoatDrive) {
        At<int16_t>(game::kPlayerPad + game::kPadButtonCross) = kButtonDown;
        At<int16_t>(game::kPlayerPad + game::kPadLeftStickY) = 0;
        return;
    }
    if (g_phase != Phase::kPlane || !g_plane) {
        return;
    }
    const float sink = -Field<Vector>(g_plane, game::kPhysicalMoveSpeed).z;
    const float below = g_startHeight - Position(g_plane).z;
    const float stick = std::clamp(sink * kSinkGain + below * kHeightGain, -kStickLimit,
                                   kStickLimit);
    At<int16_t>(game::kPlayerPad + game::kPadButtonCross) = kButtonDown;
    At<int16_t>(game::kPlayerPad + game::kPadLeftStickY) = static_cast<int16_t>(stick);
}

}  // namespace autotest
