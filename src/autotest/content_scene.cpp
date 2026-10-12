#include "autotest/content_scene.h"

#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/audit_addresses.h"
#include "game/render_test_addresses.h"
#include "game/render_api.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <windows.h>
#include <d3d9.h>
#include <initializer_list>

namespace autotest {
namespace {

struct Vector {
    float x, y, z;
};
DWORD g_quietSince = 0;
bool g_ready = false;
constexpr DWORD kQuietMs = 10000;

void LogDevice(const char* stage) {
    auto* device = static_cast<IDirect3DDevice9*>(game::Direct3DDevice());
    MEMORYSTATUSEX memory = {};
    memory.dwLength = sizeof(memory);
    GlobalMemoryStatusEx(&memory);
    core::Log("content test: %s device status 0x%08X, texture memory %u MiB, virtual free %u MiB",
              stage, device ? static_cast<unsigned>(device->TestCooperativeLevel()) : 0xFFFFFFFF,
              device ? device->GetAvailableTextureMem() / (1024 * 1024) : 0,
              static_cast<unsigned>(memory.ullAvailVirtual / (1024 * 1024)));
}

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

template <typename T>
T Function(const core::PatternSite& site) {
    return reinterpret_cast<T>(site.address);
}

void MoveOutside() {
    LogDevice("before scene");
    auto* player = Function<uint8_t*(__cdecl*)(int32_t)>(game::kFindPlayerPed)(-1);
    At<int32_t>(game::kCurrentArea) = 0;
    player[game::kEntityAreaCode] = 0;
    At<uint16_t>(game::kPlayerPad + game::kPadDisablePlayerControls) = 0;
    Vector position = {2495.0f, -1670.0f, 50.0f};
    const auto teleport = Function<void(__thiscall*)(void*, Vector, bool)>(game::kPedTeleport);
    teleport(player, position, false);
    Function<void(__cdecl*)(const Vector&)>(game::kLoadScene)(position);
    LogDevice("after scene");
    const auto ground = Function<float(__cdecl*)(float, float)>(game::kFindGroundZ);
    position.z = ground(position.x, position.y) + 1.0f;
    teleport(player, position, false);
    void* camera = reinterpret_cast<void*>(game::kTheCamera);
    Function<void(__thiscall*)(void*)>(game::kCameraBehindPlayer)(camera);
    Function<void(__thiscall*)(void*, float, uint16_t)>(game::kCameraFade)(
        camera, 0.1f, game::kFadeToGame);
    core::Log("content test: playable scene outside missions; controls enabled");
}

}  // namespace

bool PrepareContentScene() {
    for (const core::PatternSite* site : {&game::kPlayerOnMission, &game::kSkipCutscene,
             &game::kPedTeleport, &game::kFindPlayerPed, &game::kLoadScene,
             &game::kFindGroundZ, &game::kCameraFade, &game::kCameraBehindPlayer}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    return true;
}

bool ContentSceneReady() {
    if (At<bool>(game::kCodePause) || At<bool>(game::kUserPause)) {
        g_quietSince = 0;
        return false;
    }
    if (g_ready) {
        return true;
    }
    if (At<int8_t>(game::kCutsceneRunning)) {
        Function<void(__cdecl*)()>(game::kSkipCutscene)();
        core::Log("content test: cutscene skipped");
        g_quietSince = 0;
        return false;
    }
    if (Function<bool(__cdecl*)()>(game::kPlayerOnMission)()) {
        g_quietSince = 0;
        return false;
    }
    const DWORD now = At<uint32_t>(game::kGameTime);
    if (!g_quietSince) {
        g_quietSince = now;
    }
    if (now - g_quietSince < kQuietMs) {
        return false;
    }
    auto* device = static_cast<IDirect3DDevice9*>(game::Direct3DDevice());
    if (!device || device->TestCooperativeLevel() != D3D_OK) {
        LogDevice("waiting for device");
        g_quietSince = 0;
        return false;
    }
    MoveOutside();
    g_ready = true;
    return true;
}

}  // namespace autotest
