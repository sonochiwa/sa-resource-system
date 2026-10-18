#include "autotest/pose_test.h"

#include "autotest/clothes_test.h"
#include "autotest/edited_clip_test.h"
#include "autotest/screenshot.h"
#include "autotest/watchdog.h"
#include "clothes/clothes_keys.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/clothes_addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/pose_addresses.h"
#include "game/render_test_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <string>

namespace autotest {
namespace {

struct Vector {
    float x, y, z;
};

constexpr const char* kNames[] = {
    "settle", "jump", "fall", "weapon", "enter-car", "seated", "exit-car"};
constexpr DWORD kDurations[] = {3000, 3500, 4000, 6000, 10000, 4000, 8000};
constexpr int kPhaseCount = static_cast<int>(std::size(kNames));
using GameFunction = void(__cdecl*)();
GameFunction g_scripts = nullptr;
DWORD g_start = 0;
DWORD g_quiet = 0;
DWORD g_pauseStart = 0;
int g_phase = -1;
bool g_installed = false;
bool g_failed = false;
bool g_shot = false;
uint8_t* g_car = nullptr;
float g_baseZ = 0;
float g_minZ = 0;
float g_maxZ = 0;
uint32_t g_ammoStart = 0;
std::string g_garment;
std::string g_body;
std::wstring g_shots;
alignas(4) uint8_t g_script[game::kPoseScriptSize] = {};
uint8_t g_code[64] = {};

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

template <typename T>
T Function(const core::PatternSite& site) {
    return reinterpret_cast<T>(site.address);
}

void ScriptsProcess() {
    if (!g_installed) {
        g_scripts();
    }
}

void Command(uint16_t opcode, std::initializer_list<int32_t> values) {
    // Every caller below has at most three integer operands.
    std::memset(g_code, 0, sizeof(g_code));
    std::memcpy(g_code, &opcode, sizeof(opcode));
    size_t cursor = sizeof(opcode);
    for (int32_t value : values) {
        g_code[cursor++] = 1;
        std::memcpy(g_code + cursor, &value, sizeof(value));
        cursor += sizeof(value);
    }
    Function<void(__thiscall*)(void*)>(game::kPoseScriptInit)(g_script);
    const auto script = reinterpret_cast<uintptr_t>(g_script);
    At<uint8_t*>(script + game::kPoseScriptBaseIp) = g_code;
    At<uint8_t*>(script + game::kPoseScriptIp) = g_code;
    Function<void(__thiscall*)(void*)>(game::kPoseScriptStep)(g_script);
}

uint8_t* Player() {
    return Function<uint8_t*(__cdecl*)(int32_t)>(game::kFindPlayerPed)(-1);
}

Vector Coords() {
    Vector value = {};
    Function<Vector*(__cdecl*)(Vector*, int32_t)>(game::kFindPlayerCoors)(&value, -1);
    return value;
}

uint32_t Ammo() {
    return At<uint32_t>(reinterpret_cast<uintptr_t>(Player()) + game::kPosePedWeapons +
                        2 * game::kPoseWeaponSize + game::kPoseWeaponAmmo);
}

bool InVehicle() {
    return (Player()[game::kPosePedInVehicleByte] & 1) != 0;
}

bool Driver() {
    return g_car && At<uint8_t*>(reinterpret_cast<uintptr_t>(g_car) +
                                 game::kVehicleDriver) == Player();
}

int32_t PedRef() {
    return Function<int32_t(__cdecl*)(void*)>(game::kPosePedRef)(Player());
}

int32_t CarRef() {
    return Function<int32_t(__cdecl*)(void*)>(game::kPoseVehicleRef)(g_car);
}

void Teleport(Vector position) {
    Function<void(__thiscall*)(void*, Vector, bool)>(game::kPedTeleport)(
        Player(), position, false);
}

bool DressPlayer() {
    if (!PrepareCutscenePlayer()) {
        return false;
    }
    const auto player = reinterpret_cast<uintptr_t>(Player());
    const auto data = At<uintptr_t>(player + game::kPedPlayerData);
    const auto desc = data ? At<uintptr_t>(data + game::kPlayerDataClothes) : 0;
    if (!desc) {
        return false;
    }
    At<uint32_t>(desc + game::kClothesModelKeys) = clothes::UppercaseKey(g_garment);
    // Keep the initial skin; player_torso as clothing overlays its first texture.
    const auto setStat = Function<void(__cdecl*)(uint16_t, float)>(game::kSetStatValue);
    setStat(game::kStatFat, g_body == "fat" ? 1000.0f : 0.0f);
    setStat(game::kStatMuscle, g_body == "muscle" ? 1000.0f : 0.0f);
    Function<void(__cdecl*)(void*, bool)>(game::kRebuildPlayer)(Player(), false);
    core::Log("poses: garment %s body %s", g_garment.c_str(), g_body.c_str());
    return true;
}

bool Setup() {
    if (g_garment.empty()) {
        game::RequestModel(game::kMaleModel, game::kStreamingGameRequired);
        game::LoadAllRequestedModels(false);
        Command(0x09C7, {0, game::kMaleModel});
    } else if (!DressPlayer()) {
        return false;
    }
    Command(0x01B4, {0, 1});
    Vector position = {1700.0f, -2610.0f, 50.0f};
    Teleport(position);
    Function<void(__cdecl*)(const Vector&)>(game::kLoadScene)(position);
    position.z = Function<float(__cdecl*)(float, float)>(game::kFindGroundZ)(
                     position.x, position.y) + 1.0f;
    Teleport(position);
    void* camera = reinterpret_cast<void*>(game::kTheCamera);
    Function<void(__thiscall*)(void*)>(game::kCameraBehindPlayer)(camera);
    Function<void(__thiscall*)(void*, float, uint16_t)>(game::kCameraFade)(
        camera, 0.5f, game::kFadeToGame);
    Function<void(__cdecl*)(uint8_t, uint8_t, uint8_t)>(game::kSetGameClock)(12, 0, 1);
    const int16_t model = At<int16_t>(reinterpret_cast<uintptr_t>(Player()) +
                                     game::kEntityModelIndex);
    core::Log("poses: player model %d installed; mission scripts halted", model);
    return model == (g_garment.empty() ? game::kMaleModel : 0);
}

void BeginPhase() {
    Vector position = Coords();
    g_baseZ = g_minZ = g_maxZ = position.z;
    g_shot = false;
    core::Log("poses: phase %s", kNames[g_phase]);
    if (g_phase == 1) {
        Command(0x05BC, {PedRef(), 0});
    } else if (g_phase == 2) {
        position.z += 7.0f;
        Teleport(position);
    } else if (g_phase == 3) {
        game::RequestModel(346, game::kStreamingGameRequired);
        game::LoadAllRequestedModels(false);
        Command(0x01B2, {PedRef(), 22, 150});
        Command(0x01B9, {PedRef(), 22});
        g_ammoStart = Ammo();
    } else if (g_phase == 4) {
        g_car = Function<uint8_t*(__cdecl*)(int32_t)>(game::kVehicleCheat)(402);
        if (!g_car) {
            g_failed = true;
            core::Log("poses: FAILED to spawn car");
            return;
        }
        const auto matrix = At<uintptr_t>(reinterpret_cast<uintptr_t>(g_car) +
                                          game::kPlaceableMatrix);
        if (!matrix) {
            g_failed = true;
            return;
        }
        position = At<Vector>(matrix + game::kMatrixPosition);
        position.x -= 3.0f;
        position.z += 1.0f;
        Teleport(position);
        Command(0x05CB, {PedRef(), CarRef(), -1});
    } else if (g_phase == 6 && g_car) {
        Command(0x05CD, {PedRef(), CarRef()});
    }
}

void EndPhase() {
    bool ok = true;
    if (g_phase == 1) {
        ok = g_maxZ - g_minZ > 0.25f;
    } else if (g_phase == 2) {
        ok = g_maxZ - g_baseZ > 3.0f && Coords().z < g_baseZ + 0.6f;
    } else if (g_phase == 3) {
        ok = g_ammoStart > 0 && Ammo() < g_ammoStart;
    } else if (g_phase == 4 || g_phase == 5) {
        ok = Driver() && InVehicle();
    } else if (g_phase == 6) {
        ok = !Driver() && !InVehicle();
    }
    core::Log("poses: %s %s height %.2f..%.2f driver %d in-car %d ammo %u/%u",
              kNames[g_phase], ok ? "PASS" : "FAILED", g_minZ, g_maxZ,
              Driver(), InVehicle(), Ammo(), g_ammoStart);
    g_failed = g_failed || !ok;
}

void AimCamera() {
    Vector target = Coords();
    target.z += 0.6f;
    const Vector source = {target.x + 3.0f, target.y - 4.0f, target.z + 0.8f};
    const Vector up = {0.0f, 0.0f, 1.0f};
    void* camera = reinterpret_cast<void*>(game::kTheCamera);
    Function<void(__thiscall*)(void*, const Vector&, const Vector&)>(
        game::kSetCamPositionForFixedMode)(camera, source, up);
    Function<void(__thiscall*)(void*, const Vector&, int32_t, int32_t)>(
        game::kTakeControlNoEntity)(camera, target, game::kSwitchJumpCut,
                                    game::kCameraOwnerScript);
}

bool ReadOptions() {
    char garment[64] = {};
    const DWORD length = GetEnvironmentVariableA("RESOURCESYSTEM_POSE_GARMENT", garment,
                                                  sizeof(garment));
    if (length >= sizeof(garment)) {
        return false;
    }
    g_garment = garment;
    if (g_garment.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") !=
        std::string::npos) {
        return false;
    }
    char body[16] = {};
    const DWORD bodyLength = GetEnvironmentVariableA("RESOURCESYSTEM_POSE_BODY", body,
                                                      sizeof(body));
    if (bodyLength >= sizeof(body)) {
        return false;
    }
    g_body = bodyLength ? body : "normal";
    wchar_t shots[MAX_PATH] = {};
    const DWORD shotLength = GetEnvironmentVariableW(L"RESOURCESYSTEM_MOVEMENT_SHOTS", shots,
                                                      MAX_PATH);
    if (shotLength >= MAX_PATH) {
        return false;
    }
    g_shots = shots;
    return g_body == "normal" || g_body == "fat" || g_body == "muscle";
}

}  // namespace

bool StartPoseTest() {
    if (!ReadOptions() || !PrepareEditedClipTest()) {
        core::Log("poses: invalid options; not started");
        return false;
    }
    for (const auto* site : {&game::kPoseScriptInit, &game::kPoseScriptStep,
             &game::kSkipCutscene, &game::kPedTeleport, &game::kFindPlayerPed,
             &game::kFindPlayerCoors, &game::kLoadScene, &game::kFindGroundZ,
             &game::kCameraFade, &game::kCameraBehindPlayer, &game::kSetGameClock,
             &game::kVehicleCheat, &game::kPosePedRef, &game::kPoseVehicleRef,
             &game::kSetCamPositionForFixedMode, &game::kTakeControlNoEntity}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    if (!core::CreatePatternHook(game::kScriptsProcess,
                                 reinterpret_cast<void*>(&ScriptsProcess),
                                 reinterpret_cast<void**>(&g_scripts))) {
        return false;
    }
    if (!StartClothesCompositionTrace()) {
        core::RemovePatternHook(game::kScriptsProcess);
        return false;
    }
    return true;
}

bool RunPoseTestFrame() {
    // The intro cutscene can itself hold user pause until it is skipped.
    // End it before gating the pose clock on pause, as the player does.
    if (At<int8_t>(game::kCutsceneRunning)) {
        Function<GameFunction>(game::kSkipCutscene)();
        core::Log("poses: cutscene skipped");
        g_quiet = GetTickCount();
    }
    if (At<uint8_t>(game::kCodePause) || At<uint8_t>(game::kUserPause)) {
        if (!g_pauseStart) {
            g_pauseStart = GetTickCount();
        }
        return false;
    }
    if (g_pauseStart) {
        const DWORD paused = GetTickCount() - g_pauseStart;
        g_start += paused;
        g_quiet += g_quiet ? paused : 0;
        g_pauseStart = 0;
    }
    if (!g_installed) {
        StopWatchdog();
        if (!g_quiet) {
            g_quiet = GetTickCount();
        }
        if (GetTickCount() - g_quiet < 10000) {
            return false;
        }
        if (!Player() || !Setup()) {
            core::Log("poses: FAILED setup");
            return true;
        }
        g_installed = true;
        g_start = GetTickCount();
    }
    if (!Player()) {
        core::Log("poses: FAILED player disappeared");
        return true;
    }
    AimCamera();
    if (!RunEditedClipTest()) {
        g_start = GetTickCount();
        return false;
    }
    const DWORD elapsed = GetTickCount() - g_start;
    DWORD offset = 0;
    int phase = 0;
    while (phase < kPhaseCount && elapsed >= offset + kDurations[phase]) {
        offset += kDurations[phase++];
    }
    if (phase != g_phase) {
        if (g_phase >= 0) {
            EndPhase();
        }
        g_phase = phase;
        if (phase == kPhaseCount) {
            core::Log("poses: all phases %s", g_failed ? "FAILED" : "PASS");
            return true;
        }
        BeginPhase();
    }
    const Vector position = Coords();
    if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
        !std::isfinite(position.z)) {
        core::Log("poses: FAILED non-finite player position");
        return true;
    }
    g_minZ = std::min(g_minZ, position.z);
    g_maxZ = std::max(g_maxZ, position.z);
    const DWORD shotAt = (g_phase == 1 || g_phase == 2) ? 250 : 1500;
    if (!g_shot && !g_shots.empty() && elapsed - offset > shotAt) {
        g_failed = !SaveBackBuffer(g_shots + L"/" + std::to_wstring(phase) + L".png") ||
                   g_failed;
        g_shot = true;
    }
    return false;
}

void DrivePoseTestPad() {
    if (g_phase < 0 || g_phase >= kPhaseCount) {
        return;
    }
    const auto pad = game::kPlayerPad;
    At<int16_t>(pad + game::kPadLeftStickX) = 0;
    At<int16_t>(pad + game::kPadLeftStickY) = 0;
    At<int16_t>(pad + game::kPadButtonCross) = 0;
    At<int16_t>(pad + game::kPadButtonSquare) = 0;
    At<int16_t>(pad + game::kPosePadAim) = g_phase == 3 ? 255 : 0;
    At<int16_t>(pad + game::kPosePadFire) = g_phase == 3 ? 255 : 0;
}

}  // namespace autotest
