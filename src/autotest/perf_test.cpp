#include "autotest/perf_test.h"

#include "autotest/model_test.h"
#include "autotest/perf_stats.h"
#include "autotest/vehicle_dump.h"
#include "autotest/watchdog.h"
#include "core/call_redirect.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/anim_addresses.h"
#include "game/audit_addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/render_test_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"
#include "streaming/convert_hook.h"

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <iterator>

namespace autotest {
namespace {

struct Vector {
    float x, y, z;
};

struct Place {
    const char* name;
    float x, y;
};

using GameFunction = void(__cdecl*)();
using ScriptFunction = void(__thiscall*)(void*);
using FindPlayerPedFunction = uint8_t*(__cdecl*)(int32_t);
using VehicleCheatFunction = uint8_t*(__cdecl*)(int32_t);
using AddPedFunction = void*(__cdecl*)(int32_t, int32_t, const Vector&, bool);
using SetGameClockFunction = void(__cdecl*)(uint8_t, uint8_t, uint8_t);
using ForceWeatherFunction = void(__cdecl*)(int16_t);
using FadeFunction = void(__thiscall*)(void*, float, uint16_t);
using CameraFunction = void(__thiscall*)(void*);
using LoadSceneFunction = void(__cdecl*)(const Vector&);
using GroundFunction = float(__cdecl*)(Vector, bool*, void**);
using TeleportFunction = void(__thiscall*)(void*, Vector, bool);

// Vehicles 400-611 and the peds with a DFF (see autotest.cpp).
constexpr int32_t kFirstVehicleId = 400;
constexpr int32_t kLastVehicleId = 611;
constexpr int32_t kFirstPedId = 1;
constexpr int32_t kLastPedId = 289;

// The scene: the player on the south runway of Los Santos airport facing
// north, a grid of cars ahead of him and two rows of peds in front of them.
constexpr Place kScene = {"airport", 1700.0f, -2610.0f};
constexpr int32_t kSceneVehicles[] = {400, 401, 402, 404, 405, 410, 411, 412, 415, 419,
                                      420, 421, 426, 429, 436, 439, 445, 451, 458, 466};
constexpr int32_t kScenePeds[] = {7,  9,  10, 11, 12, 13, 14, 15, 16, 17,
                                  18, 19, 20, 21, 22, 23, 24, 25, 26, 28};
constexpr int kVehicleColumns = 4;
constexpr float kVehicleSpacingX = 6.0f;
constexpr float kVehicleSpacingY = 8.0f;
constexpr float kFirstVehicleRow = 14.0f;
constexpr int kPedColumns = 10;
constexpr float kPedSpacing = 2.0f;
constexpr float kFirstPedRow = 7.0f;
constexpr float kAboveGround = 1.0f;

// Places of the tour, each measured with traffic after the scene loaded.
constexpr Place kTour[] = {
    {"grove street", 2495.0f, -1670.0f}, {"downtown", 1480.0f, -1740.0f},
    {"idlewood", 1940.0f, -1770.0f},     {"market", 1180.0f, -1320.0f},
    {"santa maria", 410.0f, -1800.0f},   {"glen park", 2230.0f, -1260.0f},
};

constexpr double kSettleSeconds = 3.0;
constexpr double kSceneSeconds = 10.0;
constexpr double kTourSettleSeconds = 1.0;
constexpr double kTourStopSeconds = 6.0;
constexpr uint8_t kNoon = 12;
constexpr int16_t kSunny = 1;

enum class Phase { kFirstFrame, kSceneSettle, kScene, kTourSettle, kTourStop, kDone };

ScriptFunction g_scriptsProcess = nullptr;
Phase g_phase = Phase::kFirstFrame;
LARGE_INTEGER g_frequency = {};
LARGE_INTEGER g_lastFrame = {};
LARGE_INTEGER g_phaseStart = {};
size_t g_tourStop = 0;
FrameStats g_frames;
FrameStats g_stopFrames;

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

template <typename T>
T Function(const core::PatternSite& site) {
    return reinterpret_cast<T>(site.address);
}

double SecondsSince(const LARGE_INTEGER& start) {
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart - start.QuadPart) /
           static_cast<double>(g_frequency.QuadPart);
}

void StartPhase(Phase phase) {
    g_phase = phase;
    QueryPerformanceCounter(&g_phaseStart);
}

// CGame::Initialise runs the scripts once to create the player; from the
// first frame of the test on they stay halted.
void __fastcall ScriptsProcessHook(void* script, void*) {
    if (g_phase == Phase::kFirstFrame) {
        g_scriptsProcess(script);
    }
}

// Same light, weather and density every frame, whatever the game changes.
void HoldConditions(float density) {
    Function<SetGameClockFunction>(game::kSetGameClock)(kNoon, 0, 1);
    Function<ForceWeatherFunction>(game::kForceWeatherNow)(kSunny);
    At<float>(game::kPedDensityMultiplier) = density;
    At<float>(game::kCarDensityMultiplier) = density;
}

void Teleport(void* entity, const Vector& position) {
    void** vtable = *reinterpret_cast<void***>(entity);
    reinterpret_cast<TeleportFunction>(vtable[game::kEntityTeleportSlot])(
        entity, position, false);
}

bool GroundZ(float x, float y, float& height) {
    bool found = false;
    const float ground = Function<GroundFunction>(game::kFindGround3D)(
        {x, y, 1000.0f}, &found, nullptr);
    if (!found || !std::isfinite(ground)) {
        core::Log("perf: no ground at %.3f %.3f; measurement aborted", x, y);
        return false;
    }
    core::Log("perf: ground %.3f %.3f %.3f", x, y, ground);
    height = ground + kAboveGround;
    return true;
}

// Load collision before querying the ground, then face north with the camera
// behind the player. A missing surface invalidates the measurement.
bool MovePlayer(const Place& place) {
    auto* player = Function<FindPlayerPedFunction>(game::kFindPlayerPed)(-1);
    if (!player) {
        return false;
    }
    Vector position = {place.x, place.y, 0.0f};
    Function<LoadSceneFunction>(game::kLoadSceneCollision)(position);
    Function<LoadSceneFunction>(game::kLoadScene)(position);
    if (!GroundZ(place.x, place.y, position.z)) {
        return false;
    }
    Teleport(player, position);
    const auto base = reinterpret_cast<uintptr_t>(player);
    At<float>(base + game::kPedCurrentRotation) = 0.0f;
    At<float>(base + game::kPedAimingRotation) = 0.0f;
    Function<CameraFunction>(game::kCameraBehindPlayer)(reinterpret_cast<void*>(game::kTheCamera));
    return true;
}

void LoadEveryModel() {
    for (int32_t id = kFirstVehicleId; id <= kLastVehicleId; ++id) {
        void* modelInfo = game::ModelInfo(id);
        if (!modelInfo || !game::IsVehicleModel(modelInfo)) {
            continue;
        }
        game::RequestModel(id, game::kStreamingGameRequired);
        game::LoadAllRequestedModels(false);
        for (const int32_t slot : RemapTxdSlots(id)) {
            game::RequestModel(game::kTxdStreamingBase + slot, game::kStreamingGameRequired);
        }
        game::LoadAllRequestedModels(false);
        ReleaseModel(id);
    }
    for (int32_t id = kFirstPedId; id <= kLastPedId; ++id) {
        void* modelInfo = game::ModelInfo(id);
        if (modelInfo && game::IsPedModel(modelInfo)) {
            game::RequestModel(id, game::kStreamingGameRequired);
            game::LoadAllRequestedModels(false);
            ReleaseModel(id);
        }
    }
}

void LoadEveryAnimationBlock() {
    const int32_t count = At<int32_t>(game::kNumAnimBlocks);
    for (int32_t index = 0; index < count; ++index) {
        const uintptr_t block = game::kAnimBlocks + index * game::kAnimBlockSize;
        if (At<uint8_t>(block + game::kAnimBlockLoaded) != 0) {
            continue;
        }
        game::RequestModel(game::kIfpBase + index, game::kStreamingGameRequired);
        game::LoadAllRequestedModels(false);
        game::SetModelIsDeletable(game::kIfpBase + index);
        if (At<uint8_t>(block + game::kAnimBlockLoaded) != 0 &&
            At<int16_t>(block + game::kAnimBlockReferences) == 0) {
            game::RemoveModel(game::kIfpBase + index);
        }
    }
}

void LoadTest() {
    LARGE_INTEGER start = {};
    QueryPerformanceCounter(&start);
    SetLoadRecording(true);
    LoadEveryModel();
    LoadEveryAnimationBlock();
    SetLoadRecording(false);
    core::Log("perf: load test %.1f s", SecondsSince(start));
    LogLoadSummary("load test");
}

bool SpawnVehicles() {
    const auto spawn = Function<VehicleCheatFunction>(game::kVehicleCheat);
    int spawned = 0;
    for (size_t i = 0; i < std::size(kSceneVehicles); ++i) {
        uint8_t* vehicle = spawn(kSceneVehicles[i]);
        if (!vehicle) {
            continue;
        }
        const float x = kScene.x + (static_cast<float>(i % kVehicleColumns) -
                                    0.5f * (kVehicleColumns - 1)) * kVehicleSpacingX;
        const float y = kScene.y + kFirstVehicleRow +
                        static_cast<float>(i / kVehicleColumns) * kVehicleSpacingY;
        float z = 0.0f;
        if (!GroundZ(x, y, z)) {
            return false;
        }
        Teleport(vehicle, {x, y, z});
        At<uint8_t>(reinterpret_cast<uintptr_t>(vehicle) + game::kVehicleCreatedBy) =
            static_cast<uint8_t>(game::kMissionVehicle);
        ++spawned;
    }
    core::Log("perf: scene: %d vehicles", spawned);
    return spawned == static_cast<int>(std::size(kSceneVehicles));
}

bool SpawnPeds() {
    const auto addPed = Function<AddPedFunction>(game::kAddPed);
    int spawned = 0;
    for (size_t i = 0; i < std::size(kScenePeds); ++i) {
        const int32_t id = kScenePeds[i];
        game::RequestModel(id, game::kStreamingGameRequired);
        game::LoadAllRequestedModels(false);
        const float x = kScene.x + (static_cast<float>(i % kPedColumns) -
                                    0.5f * (kPedColumns - 1)) * kPedSpacing;
        const float y = kScene.y + kFirstPedRow + static_cast<float>(i / kPedColumns) * kPedSpacing;
        float z = 0.0f;
        if (!GroundZ(x, y, z)) {
            return false;
        }
        spawned += addPed(game::kPedTypeCivilianMale, id, {x, y, z}, false) ? 1 : 0;
        game::SetModelIsDeletable(id);
    }
    core::Log("perf: scene: %d peds", spawned);
    return spawned == static_cast<int>(std::size(kScenePeds));
}

void FirstFrame() {
    StopWatchdog();
    QueryPerformanceFrequency(&g_frequency);
    StartLoadTiming();
    HoldConditions(0.0f);
    Function<FadeFunction>(game::kCameraFade)(reinterpret_cast<void*>(game::kTheCamera), 0.1f,
                                               game::kFadeToGame);
    LoadTest();
    if (!MovePlayer(kScene) || !SpawnVehicles() || !SpawnPeds()) {
        core::Log("perf: setup FAILED");
        g_phase = Phase::kDone;
        return;
    }
    core::Log("perf: setup PASS");
    StartPhase(Phase::kSceneSettle);
}

// The loads of LoadScene at each stop are logged apart from those while the
// player stands there: they are the burst a teleport or a fast drive causes.
void StartTourStop() {
    const Place& place = kTour[g_tourStop];
    SetLoadRecording(true);
    const bool placed = MovePlayer(place);
    SetLoadRecording(false);
    if (!placed) {
        core::Log("perf: tour FAILED");
        g_phase = Phase::kDone;
        return;
    }
    core::Log("perf: tour stop %s", place.name);
    StartPhase(Phase::kTourSettle);
}

// One frame of the scene and the tour: the frame that just ended is kept
// while a measuring phase runs.
void MeasureFrame(double frameMilliseconds) {
    const double elapsed = SecondsSince(g_phaseStart);
    switch (g_phase) {
    case Phase::kSceneSettle:
        HoldConditions(0.0f);
        if (elapsed >= kSettleSeconds) {
            StartPhase(Phase::kScene);
        }
        break;
    case Phase::kScene:
        HoldConditions(0.0f);
        g_frames.Add(frameMilliseconds);
        if (elapsed >= kSceneSeconds) {
            g_frames.Log("scene");
            StartTourStop();
        }
        break;
    case Phase::kTourSettle:
        HoldConditions(1.0f);
        if (elapsed >= kTourSettleSeconds) {
            SetLoadRecording(true);
            StartPhase(Phase::kTourStop);
        }
        break;
    case Phase::kTourStop:
        HoldConditions(1.0f);
        g_frames.Add(frameMilliseconds);
        g_stopFrames.Add(frameMilliseconds);
        if (elapsed < kTourStopSeconds) {
            break;
        }
        SetLoadRecording(false);
        g_stopFrames.Log(kTour[g_tourStop].name);
        if (++g_tourStop < std::size(kTour)) {
            StartTourStop();
            break;
        }
        g_frames.Log("tour");
        LogLoadSummary("tour");
        g_phase = Phase::kDone;
        break;
    default:
        break;
    }
}

}  // namespace

bool StartPerfTest() {
    const core::PatternSite* called[] = {
        &game::kFindPlayerPed, &game::kVehicleCheat,    &game::kAddPed,
        &game::kSetGameClock,  &game::kForceWeatherNow, &game::kCameraFade,
        &game::kCameraBehindPlayer, &game::kLoadScene, &game::kLoadSceneCollision,
        &game::kFindGround3D,
        &game::kFindTxdSlot,
    };
    for (const core::PatternSite* site : called) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    return streaming::CreateConvertHook() &&
           core::RedirectCall(game::kScriptsProcessCall,
                              reinterpret_cast<void*>(&ScriptsProcessHook),
                              reinterpret_cast<void**>(&g_scriptsProcess));
}

bool RunPerfTestFrame() {
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    if (g_phase == Phase::kFirstFrame) {
        FirstFrame();
    } else {
        MeasureFrame(static_cast<double>(now.QuadPart - g_lastFrame.QuadPart) * 1000.0 /
                     static_cast<double>(g_frequency.QuadPart));
    }
    g_lastFrame = now;
    return g_phase == Phase::kDone;
}

}  // namespace autotest
