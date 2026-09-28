#include "autotest/render_test.h"

#include "autotest/screenshot.h"
#include "autotest/test_object.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/module.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/debug_addresses.h"
#include "game/frontend.h"
#include "game/game_api.h"
#include "game/render_test_addresses.h"
#include "game/test_addresses.h"
#include "render/mesh_draw.h"
#include "render/pipelines.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace autotest {
namespace {

constexpr wchar_t kVariable[] = L"RESOURCESYSTEM_RENDER_TEST";
constexpr wchar_t kLabelVariable[] = L"RESOURCESYSTEM_RENDER_LABEL";
constexpr wchar_t kObjectFile[] = L"\\assets\\pbrtestball.glb";
constexpr wchar_t kShotDirectory[] = L"\\shots\\";
constexpr int32_t kGameStatePlaying = 9;
constexpr int32_t kInfernus = 411;
constexpr int32_t kMale01 = 7;
// Time without a cutscene before the spawn (the new game opens with the
// intro cutscenes, which the test skips), then per phase the time for the
// world to stream in and settle, and the frames measured.
constexpr ULONGLONG kQuietMilliseconds = 10000;
constexpr ULONGLONG kSettleMilliseconds = 4000;
constexpr size_t kMeasuredFrames = 600;

struct Vector {
    float x, y, z;
};

struct Phase {
    uint8_t hour;
    bool pbr;
    const wchar_t* name;
};
constexpr Phase kPhases[] = {
    {12, true, L"day-pbr"},
    {12, false, L"day-stock"},
    {0, true, L"night-pbr"},
    {0, false, L"night-stock"},
};
constexpr size_t kPhaseCount = sizeof(kPhases) / sizeof(kPhases[0]);

using GameFunction = void(__cdecl*)();
using ShowRasterFunction = void*(__cdecl*)(void*);
using VehicleCheatFunction = uint8_t*(__cdecl*)(int32_t);
using AddPedFunction = uint8_t*(__cdecl*)(int32_t, int32_t, const Vector&, bool);
using SetClockFunction = void(__cdecl*)(uint32_t, uint32_t, uint32_t);
using WeatherFunction = void(__cdecl*)(int32_t);
using FixedModeFunction = void(__thiscall*)(void*, const Vector&, const Vector&);
using TakeControlFunction = void(__thiscall*)(void*, const Vector&, int32_t, int32_t);
using FindPlayerFunction = uint8_t*(__cdecl*)(int32_t);
using TeleportFunction = void(__thiscall*)(uint8_t*, Vector, bool);

GameFunction g_updatePads = nullptr;
GameFunction g_gameProcess = nullptr;
GameFunction g_renderWorld = nullptr;
ShowRasterFunction g_showRaster = nullptr;
std::wstring g_directory;
std::wstring g_label = L"run";
bool g_started = false;
bool g_spawned = false;
ULONGLONG g_quietSince = 0;
size_t g_phase = 0;
ULONGLONG g_phaseStart = 0;
bool g_measuring = false;
bool g_shotPending = false;
bool g_done = false;
uint8_t g_frameLimiter = 0;
int32_t g_radarMode = 0;
LARGE_INTEGER g_lastPresent = {};
std::vector<double> g_frameTimes;
Vector g_cameraSource = {};
Vector g_cameraTarget = {};

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

template <typename Function>
Function Call(const core::PatternSite& site) {
    return reinterpret_cast<Function>(site.address);
}

std::wstring ReadVariable(const wchar_t* name) {
    wchar_t value[MAX_PATH] = {};
    const DWORD length = GetEnvironmentVariableW(name, value, MAX_PATH);
    return length > 0 && length < MAX_PATH ? std::wstring(value, length) : std::wstring();
}

Vector ReadVector(const uint8_t* matrix, size_t offset) {
    const auto* values = reinterpret_cast<const float*>(matrix + offset);
    return {values[0], values[1], values[2]};
}

Vector Offset(const Vector& base, const Vector& right, float r, const Vector& forward, float f,
              float up) {
    return {base.x + right.x * r + forward.x * f, base.y + right.y * r + forward.y * f,
            base.z + right.z * r + forward.z * f + up};
}

// The intro mission plays cutscenes and moves the camera; every frame the
// test skips a running cutscene and takes the camera back.
void HoldCamera() {
    if (At<int8_t>(game::kCutsceneRunning) != 0) {
        Call<GameFunction>(game::kSkipCutscene)();
        core::Log("render test: cutscene skipped");
    }
    const Vector up = {0.0f, 0.0f, 1.0f};
    void* camera = reinterpret_cast<void*>(game::kTheCamera);
    Call<FixedModeFunction>(game::kSetCamPositionForFixedMode)(camera, g_cameraSource, up);
    Call<TakeControlFunction>(game::kTakeControlNoEntity)(camera, g_cameraTarget,
                                                          game::kSwitchJumpCut,
                                                          game::kCameraOwnerScript);
}

void HoldScene() {
    Call<SetClockFunction>(game::kSetGameClock)(kPhases[g_phase].hour, 0, 0);
    Call<WeatherFunction>(game::kForceWeatherNow)(game::kWeatherExtraSunny);
    At<bool>(game::kDisplayHud) = false;
    At<bool>(game::kMenuHudOn) = false;
    At<uint8_t>(game::kMenuFrameLimiter) = 0;
    At<int32_t>(game::kMenuRadarMode) = game::kRadarOff;
}

// The scene sits at a fixed place of the Grove Street cul-de-sac, whatever
// the intro mission did with the player: the infernus facing north, the test
// object on its right, male01 on its left, the camera north of the car
// looking back at all three, and the player behind the camera.
void Spawn() {
    const Vector car = {2495.0f, -1666.0f, 13.9f};
    const Vector right = {1.0f, 0.0f, 0.0f};
    const Vector forward = {0.0f, 1.0f, 0.0f};
    uint8_t* player = Call<FindPlayerFunction>(game::kFindPlayerPed)(-1);
    if (player) {
        Call<TeleportFunction>(game::kPedTeleport)(player, Offset(car, right, 0.0f, forward, 14.0f,
                                                                  -0.4f),
                                                   false);
    }
    uint8_t* vehicle = Call<VehicleCheatFunction>(game::kVehicleCheat)(kInfernus);
    if (!vehicle) {
        core::Log("render test: the infernus could not be spawned");
        return;
    }
    Call<TeleportFunction>(game::kAutomobileTeleport)(vehicle, car, true);
    const Vector object = Offset(car, right, 3.8f, forward, 0.5f, -0.55f);
    PlaceTestObject(object.x, object.y, object.z);
    const Vector pedAt = Offset(car, right, -2.2f, forward, 1.5f, 0.0f);
    const uint8_t* ped =
        Call<AddPedFunction>(game::kAddPed)(game::kPedTypeCivilianMale, kMale01, pedAt, false);
    g_cameraSource = Offset(car, right, -1.5f, forward, 7.5f, 1.0f);
    g_cameraTarget = Offset(car, right, 0.8f, forward, 0.0f, -0.2f);
    core::Log("render test: infernus at %.1f %.1f %.1f, ped %s, player %s", car.x, car.y, car.z,
              ped ? "added" : "NOT added", player ? "moved" : "NOT found");
}

void ReportPhase() {
    std::vector<double> times = g_frameTimes;
    std::sort(times.begin(), times.end());
    double sum = 0.0;
    for (const double time : times) {
        sum += time;
    }
    const double mean = times.empty() ? 0.0 : sum / static_cast<double>(times.size());
    const double median = times.empty() ? 0.0 : times[times.size() / 2];
    const double p95 = times.empty() ? 0.0 : times[times.size() * 95 / 100];
    const render::RenderStats stats = render::TakeRenderStats();
    const double frames = static_cast<double>(std::max<size_t>(times.size(), 1));
    core::Log("render test: %ls: %u frames, mean %.3f ms, median %.3f ms, p95 %.3f ms, "
              "per frame %.1f PBR atomics, %.1f PBR meshes, %.3f ms in PBR draws",
              kPhases[g_phase].name, static_cast<unsigned>(times.size()), mean, median, p95,
              static_cast<double>(stats.atomics) / frames,
              static_cast<double>(stats.meshes) / frames, stats.milliseconds / frames);
}

void Finish() {
    g_done = true;
    At<uint8_t>(game::kMenuFrameLimiter) = g_frameLimiter;
    At<int32_t>(game::kMenuRadarMode) = g_radarMode;
    At<bool>(game::kDisplayHud) = true;
    At<bool>(game::kMenuHudOn) = true;
    render::SetPbrEnabled(true);
    core::Log("autotest: finished");
    game::RequestQuit();
}

void Start() {
    g_started = true;
    g_frameLimiter = At<uint8_t>(game::kMenuFrameLimiter);
    g_radarMode = At<int32_t>(game::kMenuRadarMode);
    LoadTestObject(g_directory + kObjectFile);
    game::RequestModel(kMale01, game::kStreamingGameRequired);
    game::LoadAllRequestedModels(false);
    core::Log("render test: in game");
}

// Skips the intro cutscenes and spawns once none has run for a while.
void WaitForScene(ULONGLONG now) {
    if (At<int8_t>(game::kCutsceneRunning) != 0) {
        Call<GameFunction>(game::kSkipCutscene)();
        g_quietSince = 0;
        return;
    }
    if (g_quietSince == 0) {
        g_quietSince = now;
    } else if (now - g_quietSince >= kQuietMilliseconds) {
        Spawn();
        g_spawned = true;
        g_phaseStart = 0;
    }
}

void Step() {
    const ULONGLONG now = GetTickCount64();
    if (!g_started) {
        Start();
    }
    HoldScene();
    if (!g_spawned) {
        WaitForScene(now);
        return;
    }
    HoldCamera();
    if (g_shotPending) {
        return;
    }
    if (g_phaseStart == 0) {
        g_phaseStart = now;
        g_measuring = false;
        render::SetPbrEnabled(kPhases[g_phase].pbr);
        core::Log("render test: phase %ls", kPhases[g_phase].name);
    } else if (!g_measuring && now - g_phaseStart >= kSettleMilliseconds) {
        g_measuring = true;
        g_frameTimes.clear();
        render::TakeRenderStats();
    } else if (g_measuring && g_frameTimes.size() >= kMeasuredFrames) {
        ReportPhase();
        g_shotPending = true;
    }
}

void __cdecl UpdatePadsHook() {
    game::SkipToNewGame();
    g_updatePads();
}

void __cdecl GameProcessHook() {
    if (!g_done && game::GameState() == kGameStatePlaying) {
        Step();
    }
    g_gameProcess();
}

void __cdecl RenderWorldHook() {
    g_renderWorld();
    RenderTestObject();
}

// The finished frame, before it is presented.
void* __cdecl ShowRasterHook(void* camera) {
    LARGE_INTEGER now = {};
    LARGE_INTEGER frequency = {};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    if (g_lastPresent.QuadPart != 0) {
        const double ticks = static_cast<double>(now.QuadPart - g_lastPresent.QuadPart);
        g_frameTimes.push_back(1000.0 * ticks / static_cast<double>(frequency.QuadPart));
    }
    g_lastPresent = now;
    if (g_shotPending && !g_done) {
        SaveBackBuffer(g_directory + kShotDirectory + g_label + L"-" + kPhases[g_phase].name +
                       L".png");
        g_shotPending = false;
        g_phaseStart = 0;
        if (++g_phase == kPhaseCount) {
            g_phase = kPhaseCount - 1;
            Finish();
        }
    }
    return g_showRaster(camera);
}

bool VerifySites() {
    const core::PatternSite* sites[] = {
        &game::kSetGameClock,
        &game::kForceWeatherNow,
        &game::kSetCamPositionForFixedMode,
        &game::kTakeControlNoEntity,
        &game::kBuildingAtomicSetupAll,
        &game::kNightPreRenderUpdate,
        &game::kRpClumpForAllAtomics,
        &game::kRpClumpRender,
        &game::kTexDictionaryStreamRead,
        &game::kTexDictionarySetCurrent,
        &game::kTexDictionaryGetCurrent,
        &game::kVehicleCheat,
        &game::kAddPed,
        &game::kSkipCutscene,
        &game::kFindPlayerPed,
        &game::kPedTeleport,
        &game::kAutomobileTeleport,
    };
    bool ok = game::VerifyAutotestSites();
    for (const core::PatternSite* site : sites) {
        ok = core::VerifyPattern(*site) && ok;
    }
    return ok;
}

}  // namespace

bool CreateRenderTestHooks() {
    g_directory = ReadVariable(kVariable);
    if (g_directory.empty()) {
        return false;
    }
    const std::wstring label = ReadVariable(kLabelVariable);
    g_label = label.empty() ? g_label : label;
    CreateDirectoryW((g_directory + kShotDirectory).c_str(), nullptr);
    if (!VerifySites()) {
        core::Log("render test: unexpected code, not started");
        return false;
    }
    const bool hooked =
        core::CreateHook(game::kUpdatePads, reinterpret_cast<void*>(&UpdatePadsHook),
                         reinterpret_cast<void**>(&g_updatePads), true) &&
        core::CreateHook(game::kGameProcess, reinterpret_cast<void*>(&GameProcessHook),
                         reinterpret_cast<void**>(&g_gameProcess)) &&
        core::CreatePatternHook(game::kRenderEverythingBarRoads,
                                reinterpret_cast<void*>(&RenderWorldHook),
                                reinterpret_cast<void**>(&g_renderWorld)) &&
        core::CreatePatternHook(game::kShowRaster, reinterpret_cast<void*>(&ShowRasterHook),
                                reinterpret_cast<void**>(&g_showRaster));
    if (!hooked) {
        core::RemoveHook(game::kUpdatePads);
        core::RemoveHook(game::kGameProcess);
        core::RemovePatternHook(game::kRenderEverythingBarRoads);
        core::Log("render test: hooks could not be created");
        return false;
    }
    core::Log("render test: output %s, label %s", core::Narrow(g_directory).c_str(),
              core::Narrow(g_label).c_str());
    return true;
}

}  // namespace autotest
