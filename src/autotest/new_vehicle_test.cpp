#include "autotest/new_vehicle_test.h"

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

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <map>
#include <set>
#include <string>

namespace autotest {
namespace {

// The parent first, then its clone.
constexpr const char* kPoliceCars[] = {"vehicles/copcarla", "vehicles/testcop"};
constexpr const char* kBoatClone = "vehicles/testboat";
constexpr const char* kPlaneClone = "vehicles/testplane";

// Frames of the police part; the boat part starts after the content test
// saved.
constexpr int32_t kSpawnFrame = 90;
constexpr int32_t kSirenFrame = 100;
constexpr int32_t kBoatFrame = 170;
// Metres the parent moves aside from the spot the cheat spawner reuses.
constexpr float kParentAside = 6.0f;
// The siren lights change colour every 256 ms and repeat after 1024 ms
// (CAutomobile::PreRender); two whole cycles are recorded.
constexpr uint32_t kSirenMilliseconds = 2100;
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
using RegisterCoronaFunction = void(__cdecl*)(uint32_t, void*, uint8_t, uint8_t, uint8_t, uint8_t,
                                              const Vector*, float, float, uint8_t, uint8_t,
                                              uint8_t, uint8_t, uint8_t, float, bool, float,
                                              bool, float, bool, bool);

enum class Phase { kPolice, kBoat, kPlane, kDone };

Phase g_phase = Phase::kPolice;
uint8_t* g_police[2] = {};
RegisterCoronaFunction g_registerCorona = nullptr;
// Every RegisterCorona call, and those attached to each police car.
uint32_t g_coronaCalls = 0;
uint32_t g_attachedCalls[2] = {};
// The siren lights CAutomobile::PreRender registered for each police car:
// light number, position relative to the car and colour, before the siren
// was switched on and, per game frame, while it was on.
std::set<std::string> g_idleLights[2];
std::map<int32_t, std::set<std::string>> g_sirenLights[2];
int32_t g_frame = 0;
uint32_t g_sirenStart = 0;
bool g_sirenOn = false;
bool g_policeChecked = false;
uint8_t* g_boat = nullptr;
uint8_t* g_plane = nullptr;
Vector g_water = {};
uint32_t g_start = 0;
uint32_t g_lastLog = 0;
float g_lowest = 0.0f;
// The lowest throttle input the plane read from the pad after its first second.
float g_throttle = 0.0f;
int g_rewarps = 0;
float g_startHeight = 0.0f;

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
        Field<uint32_t>(vehicle, game::kVehicleCreatedBy) = game::kMissionVehicle;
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

// Records the siren lights of the police cars: coronas attached to the car
// with the IDs CAutomobile::PreRender gives them (vehicle + 0x15 + light,
// whatever code made the call); the position is relative to the car.
void __cdecl RegisterCoronaHook(uint32_t id, void* attachTo, uint8_t r, uint8_t g, uint8_t b,
                                uint8_t alpha, const Vector* pos, float size, float farClip,
                                uint8_t type, uint8_t flare, uint8_t reflection, uint8_t los,
                                uint8_t trail, float normalAngle, bool neonFade, float pull,
                                bool fullBright, float fadeSpeed, bool onlyFromBelow,
                                bool whiteCore) {
    ++g_coronaCalls;
    for (size_t i = 0; i < std::size(g_police); ++i) {
        if (!g_police[i] || attachTo != g_police[i]) {
            continue;
        }
        ++g_attachedCalls[i];
        const auto car = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(attachTo));
        const uint32_t light = id - car - game::kSirenCoronaIdBase;
        if (light >= game::kSirenLightCount) {
            continue;
        }
        char key[96];
        std::snprintf(key, sizeof(key),
                      "light %u pos=(%.4f %.4f %.4f) rgba=%u,%u,%u,%u size=%.3f", light,
                      pos->x, pos->y, pos->z, r, g, b, alpha, size);
        if (g_sirenOn) {
            g_sirenLights[i][g_frame].insert(key);
        } else {
            g_idleLights[i].insert(key);
        }
    }
    g_registerCorona(id, attachTo, r, g, b, alpha, pos, size, farClip, type, flare, reflection,
                     los, trail, normalAngle, neonFade, pull, fullBright, fadeSpeed,
                     onlyFromBelow, whiteCore);
}

std::string Joined(const std::set<std::string>& values) {
    std::string text;
    for (const std::string& value : values) {
        text += (text.empty() ? "" : "; ") + value;
    }
    return text.empty() ? "none" : text;
}

void LogHandling(const char* path, uint8_t* vehicle) {
    const int16_t model = Field<int16_t>(vehicle, 0x22);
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

// The colour of each light depends on the game time only, so in a frame in
// which the engine pre-rendered both cars they register the same lights.
void CheckPolice() {
    std::set<std::string> all[2];
    for (size_t i = 0; i < std::size(g_police); ++i) {
        uint8_t* vehicle = g_police[i];
        if (!vehicle) {
            continue;
        }
        for (const auto& [frame, lights] : g_sirenLights[i]) {
            all[i].insert(lights.begin(), lights.end());
        }
        core::Log("new vehicle test: %s: %u coronas attached to it of %u registered; law "
                  "enforcement %d, siren %d, siren flag %d, lights before the siren: %s; siren "
                  "lights in %u frames: %s",
                  kPoliceCars[i], g_attachedCalls[i], g_coronaCalls,
                  Flag(game::kIsLawEnforcementVehicle, vehicle), Flag(game::kUsesSiren, vehicle),
                  (Field<uint8_t>(vehicle, game::kVehicleSirenByte) & game::kVehicleSirenBit) != 0,
                  Joined(g_idleLights[i]).c_str(),
                  static_cast<unsigned>(g_sirenLights[i].size()), Joined(all[i]).c_str());
        LogHandling(kPoliceCars[i], vehicle);
    }
    if (!g_police[0] || !g_police[1]) {
        return;
    }
    if (all[0].empty()) {
        core::Log("new vehicle test: %s registered no siren light (not pre-rendered); siren NOT "
                  "TESTED",
                  kPoliceCars[0]);
        return;
    }
    int32_t compared = 0;
    int32_t differing = 0;
    for (const auto& [frame, lights] : g_sirenLights[0]) {
        const auto clone = g_sirenLights[1].find(frame);
        if (clone == g_sirenLights[1].end()) {
            continue;
        }
        ++compared;
        if (clone->second != lights && ++differing <= 3) {
            core::Log("new vehicle test: frame %d: %s %s; %s %s", frame, kPoliceCars[0],
                      Joined(lights).c_str(), kPoliceCars[1], Joined(clone->second).c_str());
        }
    }
    const bool same = compared > 0 && differing == 0 && all[0] == all[1];
    core::Log("new vehicle test: %s siren lights %s %s's (%d frames with both cars, %d "
              "differ; %u distinct lights against %u)",
              kPoliceCars[1], same ? "match" : "DO NOT MATCH", kPoliceCars[0], compared,
              differing, static_cast<unsigned>(all[1].size()),
              static_cast<unsigned>(all[0].size()));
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
    } else if (frame == kSirenFrame) {
        for (size_t i = 0; i < std::size(g_police); ++i) {
            if (g_police[i]) {
                Field<uint8_t>(g_police[i], game::kVehicleSirenByte) |= game::kVehicleSirenBit;
            }
        }
        g_sirenOn = true;
        g_sirenStart = Now();
    } else if (g_sirenOn && !g_policeChecked && Now() - g_sirenStart >= kSirenMilliseconds) {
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
bool KeepPlayerAtControls() {
    const bool driving = Field<void*>(g_plane, game::kVehicleDriver) == Player();
    if (!driving) {
        reinterpret_cast<PedInCarFunction>(game::kSetPedInCarDirect.address)(Player(), g_plane,
                                                                              0, true);
    }
    Field<uint8_t>(g_plane, game::kEntityStatusByte) &= game::kEntityStatusKeep;
    return !driving;
}

void StartPlane() {
    g_plane = Spawn(kPlaneClone);
    if (!g_plane) {
        g_phase = Phase::kDone;
        return;
    }
    Teleport(g_plane, {g_water.x, g_water.y, g_water.z + kPlaneHeight});
    KeepPlayerAtControls();
    const Vector forward = *reinterpret_cast<Vector*>(
        Field<uint8_t*>(g_plane, game::kPlaceableMatrix) + game::kMatrixForward);
    Field<Vector>(g_plane, game::kPhysicalMoveSpeed) = {forward.x * kPlaneSpeed,
                                                        forward.y * kPlaneSpeed,
                                                        forward.z * kPlaneSpeed};
    LogHandling(kPlaneClone, g_plane);
    Field<uint8_t>(g_plane, game::kVehicleEngineByte) |= game::kVehicleEngineBit;
    core::Log("new vehicle test: %s: the player %s its driver", kPlaneClone,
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
        g_phase = Phase::kPlane;
    }
}

void RunPlane() {
    if (!g_plane) {
        StartPlane();
        return;
    }
    g_rewarps += KeepPlayerAtControls() ? 1 : 0;
    // The pad reaches the plane once the player sits in it; the first second
    // is left out.
    if (Now() - g_start >= kLogMilliseconds) {
        g_throttle = std::min(g_throttle, Field<float>(g_plane, game::kPlaneThrottle));
    }
    if (Measure(kPlaneClone, g_plane)) {
        const bool airborne = g_lowest > g_startHeight - kAllowedDrop;
        core::Log("new vehicle test: %s %s (lowest %.1f, started at %.1f), throttle input at "
                  "least %.2f %s, the player put back at the controls %d times",
                  kPlaneClone, airborne ? "stays airborne" : "DOES NOT STAY AIRBORNE", g_lowest,
                  g_startHeight, g_throttle,
                  g_throttle >= kFullThrottle ? "(held)" : "(NOT HELD)", g_rewarps);
        g_phase = Phase::kDone;
    }
}

}  // namespace

bool PrepareNewVehicleTest() {
    for (const core::PatternSite* site :
         {&game::kSetPedInCarDirect, &game::kGetWaterLevelNoWaves, &game::kLoadScene,
          &game::kFindPlayerPed, &game::kIsLawEnforcementVehicle, &game::kUsesSiren}) {
        if (!core::VerifyPattern(*site)) {
            core::Log("new vehicle test: unexpected code, not started");
            return false;
        }
    }
    if (!core::CreatePatternHook(game::kRegisterCorona,
                                 reinterpret_cast<void*>(&RegisterCoronaHook),
                                 reinterpret_cast<void**>(&g_registerCorona))) {
        core::Log("new vehicle test: CCoronas::RegisterCorona not hooked, not started");
        return false;
    }
    return true;
}

bool RunNewVehicleTest(int32_t frame) {
    g_frame = frame;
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
    case Phase::kDone:
        return true;
    }
    return true;
}

// Full throttle; the stick pulls back (positive Y, nose up) as the plane
// sinks below its start height or loses height, as a pilot holding level
// flight would.
void DriveNewVehiclePad() {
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
