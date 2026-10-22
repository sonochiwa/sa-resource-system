#include "autotest/profile_test.h"

#include "autotest/profile_ground.h"
#include "autotest/profile_scenes.h"
#include "autotest/save_start.h"
#include "autotest/screenshot.h"
#include "core/call_redirect.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/module.h"
#include "core/pattern_hook.h"
#include "game/audit_addresses.h"
#include "game/debug_addresses.h"
#include "game/frontend.h"
#include "game/loader_addresses.h"
#include "game/profile_addresses.h"
#include "game/render_test_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"
#include "profile/device_counters.h"
#include "profile/frame_recorder.h"
#include "profile/stage_hooks.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace autotest {
namespace {

constexpr wchar_t kVariable[] = L"RESOURCESYSTEM_PROFILE_TEST";
constexpr wchar_t kScenesVariable[] = L"RESOURCESYSTEM_PROFILE_SCENES";
constexpr wchar_t kLabelVariable[] = L"RESOURCESYSTEM_PROFILE_LABEL";
constexpr wchar_t kCaptureVariable[] = L"RESOURCESYSTEM_PROFILE_CAPTURES";
constexpr wchar_t kRoadVariable[] = L"RESOURCESYSTEM_PROFILE_ROAD_ROUTE";
constexpr double kCaptureSeconds = 3.0;
constexpr int32_t kGameStatePlaying = 9;
// A scene is recorded once the streaming has had nothing requested for
// kQuietSeconds, but not before kMinSettleSeconds and at the latest after
// kMaxSettleSeconds.
constexpr double kMinSettleSeconds = 5.0;
constexpr double kQuietSeconds = 2.0;
constexpr double kMaxSettleSeconds = 30.0;
constexpr uint8_t kNoon = 12;
constexpr float kNormalDensity = 1.0f;
constexpr float kPlayerAboveGround = 1.0f;
constexpr float kLoadHeight = 50.0f;
// The camera of a path follows the ground with this rate (per second) and
// stays at least kMinCameraClearance above it; the sea is at height 0.
constexpr float kCameraFollowRate = 4.0f;
constexpr float kMinCameraClearance = 1.5f;
constexpr float kSeaLevel = 0.0f;
constexpr float kViewDistance = 50.0f;
// A ground height change below this keeps the player where he stands.
constexpr float kGroundChange = 0.5f;
constexpr float kDegrees = 3.14159265f / 180.0f;
constexpr int kTimerSamples = 100000;

struct Vector {
    float x, y, z;
};

enum class Step { kWaitGame, kPlace, kSettle, kRecord, kSave, kDone };

using GameFunction = void(__cdecl*)();
using ScriptFunction = void(__thiscall*)(void*);
using FindPlayerPedFunction = uint8_t*(__cdecl*)(int32_t);
using TeleportFunction = void(__thiscall*)(uint8_t*, Vector, bool);
using LoadSceneFunction = void(__cdecl*)(const Vector&);
using SetClockFunction = void(__cdecl*)(uint8_t, uint8_t, uint8_t);
using WeatherFunction = void(__cdecl*)(int16_t);
using FadeFunction = void(__thiscall*)(void*, float, uint16_t);
using FixedModeFunction = void(__thiscall*)(void*, const Vector&, const Vector&);
using TakeControlFunction = void(__thiscall*)(void*, const Vector&, int32_t, int32_t);
using FindIplFunction = int32_t(__cdecl*)(const char*);
using RemoveIplFunction = void(__cdecl*)(int32_t);

GameFunction g_updatePads = nullptr;
ScriptFunction g_scriptsProcess = nullptr;
std::wstring g_directory;
std::wstring g_label = L"run";
std::vector<const ProfileScene*> g_scenes;
size_t g_sceneIndex = 0;
Step g_step = Step::kWaitGame;
LARGE_INTEGER g_frequency = {};
int64_t g_stepStart = 0;
int64_t g_quietSince = 0;
int64_t g_lastFrame = 0;
float g_viewGround = 0.0f;
float g_cameraZ = 0.0f;
bool g_captures = false;
uint32_t g_capture = 0;
struct CaptureEvent {
    double atMs;
    double costMs;
    bool saved;
};
std::vector<CaptureEvent> g_captureEvents;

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

double Seconds(int64_t ticks) {
    return static_cast<double>(ticks) / static_cast<double>(g_frequency.QuadPart);
}

double SecondsSince(int64_t start) {
    return Seconds(profile::Ticks() - start);
}

const ProfileScene& Scene() {
    return *g_scenes[g_sceneIndex];
}

float GroundZ(float x, float y,
              float referenceHeight = std::numeric_limits<float>::quiet_NaN()) {
    return SampleProfileGround(x, y, Scene().altitude, referenceHeight);
}

float ReferenceHeight(const ScenePoint& point) {
    return Scene().sourceHeight ? point.z : std::numeric_limits<float>::quiet_NaN();
}

void HoldConditions() {
    Call<SetClockFunction>(game::kSetGameClock)(kNoon, 0, 1);
    Call<WeatherFunction>(game::kForceWeatherNow)(game::kWeatherExtraSunny);
    At<float>(game::kPedDensityMultiplier) = kNormalDensity;
    At<float>(game::kCarDensityMultiplier) = kNormalDensity;
    At<uint8_t>(game::kMenuFrameLimiter) = 0;
    if (At<int8_t>(game::kCutsceneRunning) != 0) {
        Call<GameFunction>(game::kSkipCutscene)();
    }
}

void TeleportPlayer(const Vector& position) {
    uint8_t* player = Call<FindPlayerPedFunction>(game::kFindPlayerPed)(-1);
    if (player) {
        Call<TeleportFunction>(game::kPedTeleport)(player, position, false);
    }
}

void PointCamera(const Vector& source, const Vector& target) {
    const Vector up = {0.0f, 0.0f, 1.0f};
    void* camera = reinterpret_cast<void*>(game::kTheCamera);
    Call<FixedModeFunction>(game::kSetCamPositionForFixedMode)(camera, source, up);
    Call<TakeControlFunction>(game::kTakeControlNoEntity)(camera, target, game::kSwitchJumpCut,
                                                          game::kCameraOwnerScript);
    profile::SetPosition(source.x, source.y, source.z);
}

// While the scene settles, the collision around it streams in and the ground
// the camera and the player stand on becomes known; the view is fixed once
// the recording starts.
void HoldFixedView(bool settling) {
    const ProfileScene& scene = Scene();
    const ScenePoint at = scene.points[0];
    const float ground = std::max(GroundZ(at.x, at.y, ReferenceHeight(at)), kSeaLevel);
    if (settling && std::fabs(ground - g_viewGround) > kGroundChange) {
        g_viewGround = ground;
    }
    TeleportPlayer({at.x, at.y, g_viewGround + kPlayerAboveGround});
    const Vector source = {at.x, at.y, g_viewGround + scene.height};
    const float heading = scene.heading * kDegrees;
    const float pitch = scene.pitch * kDegrees;
    const Vector target = {source.x + std::sin(heading) * std::cos(pitch) * kViewDistance,
                           source.y + std::cos(heading) * std::cos(pitch) * kViewDistance,
                           source.z + std::sin(pitch) * kViewDistance};
    PointCamera(source, target);
}

// The camera on the path at a distance, the player on the ground below it,
// so the streaming follows them as it follows a player in a car.
void MoveAlongPath(float distance, double frameSeconds) {
    const ProfileScene& scene = Scene();
    const ScenePoint at = PathPoint(scene, distance);
    const float ground = std::max(GroundZ(at.x, at.y, ReferenceHeight(at)), kSeaLevel);
    if (scene.altitude) {
        g_cameraZ = scene.height;
    } else {
        const float follow =
            std::min(1.0f, static_cast<float>(frameSeconds) * kCameraFollowRate);
        g_cameraZ += (ground + scene.height - g_cameraZ) * follow;
        g_cameraZ = std::max(g_cameraZ, ground + kMinCameraClearance);
    }
    const ScenePoint ahead = PathPoint(scene, distance + scene.lookAhead);
    TeleportPlayer({at.x, at.y, ground + kPlayerAboveGround});
    const float targetZ = scene.sourceHeight
        ? ground + ahead.z - at.z + scene.height - scene.lookDown : g_cameraZ - scene.lookDown;
    PointCamera({at.x, at.y, g_cameraZ}, {ahead.x, ahead.y, targetZ});
}

void HoldPose(float distance, double frameSeconds, bool settling) {
    if (Scene().speed > 0.0f) {
        MoveAlongPath(distance, frameSeconds);
    } else {
        HoldFixedView(settling);
    }
}

// A road route crosses the barriers the story keeps until the state opens;
// they go as the main script's REMOVE_IPL removes them, so the camera follows
// the roads a car takes from then on.
void OpenRoads() {
    for (const char* name : game::kRoadBarrierIpls) {
        const int32_t slot = Call<FindIplFunction>(game::kFindIplSlot)(name);
        if (slot >= 0) {
            Call<RemoveIplFunction>(game::kRemoveIplAndIgnore)(slot);
        }
        core::Log("profile: road barriers %s, IPL slot %d, removed %u", name, slot,
                  slot >= 0 ? 1u : 0u);
    }
}

// Loads the world around the scene's start and puts the player there.
void PlaceScene() {
    const ProfileScene& scene = Scene();
    const ScenePoint start = scene.points[0];
    ResetProfileGround();
    if (scene.sourceHeight) {
        OpenRoads();
    }
    Vector position = {start.x, start.y,
                       scene.sourceHeight ? start.z + kPlayerAboveGround : kLoadHeight};
    TeleportPlayer(position);
    Call<LoadSceneFunction>(game::kLoadSceneCollision)(position);
    Call<LoadSceneFunction>(game::kLoadScene)(position);
    const float ground =
        std::max(GroundZ(start.x, start.y, ReferenceHeight(start)), kSeaLevel);
    position.z = ground + kPlayerAboveGround;
    TeleportPlayer(position);
    g_viewGround = ground;
    g_cameraZ = scene.altitude ? scene.height : ground + scene.height;
    core::Log("profile: scene %s at %.0f %.0f, ground %.1f", scene.name, start.x, start.y,
              ground);
    HoldPose(0.0f, 0.0, true);
}

bool Settled(int64_t now) {
    const double elapsed = Seconds(now - g_stepStart);
    if (At<int32_t>(game::kNumModelsRequested) != 0) {
        g_quietSince = now;
    }
    if (elapsed >= kMaxSettleSeconds) {
        core::Log("profile: scene %s: %d models still requested after %.0f s", Scene().name,
                  At<int32_t>(game::kNumModelsRequested), kMaxSettleSeconds);
        return true;
    }
    return elapsed >= kMinSettleSeconds && Seconds(now - g_quietSince) >= kQuietSeconds;
}

void LogRecordingStart() {
    const ProfileScene& scene = Scene();
    const float z = scene.speed > 0.0f ? g_cameraZ : g_viewGround + scene.height;
    core::Log("profile: recording %s, camera at %.0f %.0f %.1f, ground %.1f", scene.name,
              scene.points[0].x, scene.points[0].y, z, g_viewGround);
}

// The cost of the counter the profiler reads around every timed stage.
void LogTimerCost() {
    const int64_t start = profile::Ticks();
    int64_t last = start;
    for (int i = 0; i < kTimerSamples; ++i) {
        last = profile::Ticks();
    }
    core::Log("profile: QueryPerformanceCounter takes %.1f ns",
              Seconds(last - start) * 1e9 / kTimerSamples);
}

void StartTest() {
    QueryPerformanceFrequency(&g_frequency);
    auto* player = Call<FindPlayerPedFunction>(game::kFindPlayerPed)(-1);
    if (player) {
        player[game::kProfileProofByte] |= game::kProfileDamageProofs;
    }
    Call<FadeFunction>(game::kCameraFade)(reinterpret_cast<void*>(game::kTheCamera),
                                           game::kFadeSeconds, game::kFadeToScene);
    core::Log("profile: frame limiter was %u", At<uint8_t>(game::kMenuFrameLimiter));
    LogTimerCost();
    profile::InstallDeviceCounters();
}

void Finish() {
    g_step = Step::kDone;
    core::Log("autotest: finished");
    game::RequestQuit();
}

void SaveScene() {
    const ProfileScene& scene = Scene();
    LogProfileGround(scene.name, scene.altitude);
    for (const CaptureEvent& event : g_captureEvents) {
        core::Log("profile: capture at %.3f ms took %.3f ms, saved %u", event.atMs,
                  event.costMs, event.saved ? 1u : 0u);
    }
    const std::string name = scene.name;
    const std::wstring path = g_directory + L"\\" + g_label + L"-" +
                              std::wstring(name.begin(), name.end()) + L".csv";
    if (!profile::SaveRecording(path, scene.name)) {
        core::Log("profile: scene %s: results rejected or could not be written", scene.name);
    }
    if (++g_sceneIndex == g_scenes.size()) {
        Finish();
        return;
    }
    g_step = Step::kPlace;
}

void CaptureFrame(double elapsed) {
    if (!g_captures || elapsed < (g_capture + 1) * kCaptureSeconds) {
        return;
    }
    const int64_t start = profile::Ticks();
    const std::wstring scene(Scene().name,
                             Scene().name + std::char_traits<char>::length(Scene().name));
    const std::wstring path = g_directory + L"\\" + g_label + L"-" + scene + L"-" +
                              std::to_wstring(g_capture++) + L".png";
    const bool saved = SaveBackBuffer(path);
    const double costMs = Seconds(profile::Ticks() - start) * 1000.0;
    g_captureEvents.push_back({elapsed * 1000.0, costMs, saved});
}

void RunStep() {
    const int64_t now = profile::Ticks();
    const double frameSeconds = g_lastFrame != 0 ? Seconds(now - g_lastFrame) : 0.0;
    g_lastFrame = now;
    if (g_step == Step::kWaitGame) {
        StartTest();
        g_step = Step::kPlace;
    }
    HoldConditions();
    switch (g_step) {
    case Step::kPlace:
        PlaceScene();
        g_stepStart = now;
        g_quietSince = now;
        g_step = Step::kSettle;
        break;
    case Step::kSettle:
        HoldPose(0.0f, frameSeconds, true);
        if (Settled(now)) {
            LogRecordingStart();
            profile::StartRecording();
            g_stepStart = now;
            g_capture = 0;
            g_captureEvents.clear();
            g_captureEvents.reserve(64);
            g_step = Step::kRecord;
        }
        break;
    case Step::kRecord: {
        const ProfileScene& scene = Scene();
        const double elapsed = SecondsSince(g_stepStart);
        const float distance = scene.speed * static_cast<float>(elapsed);
        HoldPose(distance, frameSeconds, false);
        CaptureFrame(elapsed);
        const bool done = scene.speed > 0.0f ? distance >= PathLength(scene)
                                             : elapsed >= scene.seconds;
        if (done) {
            profile::StopRecording();
            g_step = Step::kSave;
        }
        break;
    }
    case Step::kSave:
        if (profile::RecordingStopped()) {
            SaveScene();
        }
        break;
    default:
        break;
    }
    const auto* player = Call<FindPlayerPedFunction>(game::kFindPlayerPed)(-1);
    const bool dead = !player ||
        *reinterpret_cast<const float*>(player + game::kProfilePedHealth) <= 0.0f;
    const auto& ground = ProfileGround();
    if (ground.invalid || dead) {
        profile::StopRecording();
        core::SetMutedThread(0);
        LogProfileGround(Scene().name, Scene().altitude);
        core::Log("profile: rejected %s: dead %u, ground missing %u at %.3f %.3f",
                  Scene().name, dead ? 1u : 0u, ground.invalid ? 1u : 0u,
                  ground.missingX, ground.missingY);
        Finish();
    }
}

void __cdecl UpdatePadsHook() {
    profile::InstallResetObserver();
    if (DriveSaveStart(g_updatePads)) {
        return;
    }
    game::SkipToNewGame();
    g_updatePads();
    if (g_step != Step::kDone && game::GameState() == kGameStatePlaying && SaveStartReady()) {
        RunStep();
    }
}

// The scripts create the player when the new game starts; from the test's
// first frame on they stay halted, so no mission moves the player or the
// camera.
void __fastcall ScriptsProcessHook(void* script, void*) {
    if (g_step == Step::kWaitGame) {
        g_scriptsProcess(script);
    }
}

bool ReadScenes() {
    std::wstring list = ReadVariable(kScenesVariable);
    std::string names = list.empty() ? DefaultProfileScenes() : core::Narrow(list);
    size_t start = 0;
    while (start <= names.size()) {
        const size_t end = std::min(names.find(',', start), names.size());
        const std::string name = names.substr(start, end - start);
        if (name == "drive") {
            std::string error;
            if (!SetProfileDriveRoute(ReadVariable(kRoadVariable), error)) {
                core::Log("profile: drive route: %s", error.c_str());
                return false;
            }
        }
        const ProfileScene* scene = FindProfileScene(name);
        if (!scene) {
            core::Log("profile: unknown scene \"%s\"", name.c_str());
            return false;
        }
        g_scenes.push_back(scene);
        if (scene->sourceHeight) {
            core::Log("profile: road route %u points, %.1f m, ground nearest the link height",
                      static_cast<unsigned>(scene->pointCount), PathLength(*scene));
        }
        start = end + 1;
    }
    return !g_scenes.empty();
}

bool VerifySites() {
    const core::PatternSite* sites[] = {
        &game::kFindPlayerPed,   &game::kPedTeleport,       &game::kLoadScene,
        &game::kFindGround3D,    &game::kLoadSceneCollision, &game::kGetWaterLevelNoWaves,
        &game::kProfileVerticalLine,
        &game::kSetGameClock,    &game::kForceWeatherNow,
        &game::kCameraFade,      &game::kSkipCutscene,      &game::kSetCamPositionForFixedMode,
        &game::kTakeControlNoEntity, &game::kFindIplSlot,     &game::kRemoveIplAndIgnore,
    };
    bool ok = game::VerifyAutotestSites();
    for (const core::PatternSite* site : sites) {
        ok = core::VerifyPattern(*site) && ok;
    }
    return ok;
}

}  // namespace

bool CreateProfileTestHooks() {
    g_directory = ReadVariable(kVariable);
    if (g_directory.empty()) {
        return false;
    }
    const std::wstring label = ReadVariable(kLabelVariable);
    g_captures = ReadVariable(kCaptureVariable) == L"1";
    g_label = label.empty() ? g_label : label;
    core::Log("profile: results go to %s as %s-<scene>.csv", core::Narrow(g_directory).c_str(),
              core::Narrow(g_label).c_str());
    core::Log("profile: the 14 ms frame wait of Idle is %s",
              At<uint8_t>(game::kIdleFrameWait) == game::kShortJump ? "jumped over" : "in place");
    if (!ReadScenes() || !VerifySites() || !PrepareSaveStart() ||
        !profile::CreateStageHooks()) {
        core::Log("profile: the profile test cannot start");
        return false;
    }
    if (!core::RedirectCall(game::kScriptsProcessCall,
                           reinterpret_cast<void*>(&ScriptsProcessHook),
                           reinterpret_cast<void**>(&g_scriptsProcess))) {
        return false;
    }
    // Chain through the target setup's CPad::UpdatePads detours.
    return core::CreateHook(game::kUpdatePads, reinterpret_cast<void*>(&UpdatePadsHook),
                            reinterpret_cast<void**>(&g_updatePads), true);
}

}  // namespace autotest
