#include "autotest/jetpack_role_test.h"

#include "autotest/weapon_role_test.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/game_api.h"
#include "game/object_fx_test_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"
#include "game/weapon_role_test_addresses.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>

namespace autotest {
namespace {

DWORD g_requested = 0;
DWORD g_started = 0;
DWORD g_sampled = 0;
void* g_task = nullptr;
game::RwFrame* g_left = nullptr;
game::RwFrame* g_right = nullptr;
game::RwMatrix g_previousLeft = {};
game::RwMatrix g_previousRight = {};
unsigned g_samples = 0;
unsigned g_leftMoved = 0;
unsigned g_rightMoved = 0;
unsigned g_playingFx = 0;
float g_startZ = 0;
float g_maxZ = 0;
float g_maxFxTime = 0;

template <typename T>
const T& Field(const void* object, size_t offset) {
    return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(object) + offset);
}

void* Task(void* player) {
    void* intelligence = Field<void*>(player, game::kRolePedIntelligence);
    using Find = void*(__thiscall*)(void*);
    return intelligence ? reinterpret_cast<Find>(game::kRoleJetpackTask.address)(intelligence) :
                          nullptr;
}

bool Sample(void* player) {
    auto* matrix = Field<const game::RwMatrix*>(player, game::kPlaceableMatrix);
    const float fxTime = Field<float>(g_task, game::kRoleJetpackFxTime);
    if (!matrix || !std::isfinite(matrix->pos.z) || !std::isfinite(fxTime) ||
        fxTime < 0 || fxTime > 1.01f) {
        return false;
    }
    const float left = WeaponRolePoseDelta(g_left->modelling, g_previousLeft);
    const float right = WeaponRolePoseDelta(g_right->modelling, g_previousRight);
    if (!std::isfinite(left) || !std::isfinite(right)) {
        return false;
    }
    const void* first = Field<void*>(g_task, game::kRoleJetpackFx);
    const void* second = Field<void*>(g_task, game::kRoleJetpackFx + sizeof(void*));
    const bool playing = first && second &&
        Field<uint8_t>(first, game::kObjectFxPlayStatus) == 0 &&
        Field<uint8_t>(second, game::kObjectFxPlayStatus) == 0;
    g_playingFx += playing ? 1u : 0u;
    g_leftMoved += g_samples && left > 0.0001f ? 1u : 0u;
    g_rightMoved += g_samples && right > 0.0001f ? 1u : 0u;
    g_previousLeft = g_left->modelling;
    g_previousRight = g_right->modelling;
    g_maxZ = std::max(g_maxZ, matrix->pos.z);
    g_maxFxTime = std::max(g_maxFxTime, fxTime);
    ++g_samples;
    core::Log("jetpack roles: sample %u z %.6f left-delta %.6f right-delta %.6f "
              "fx-time %.6f playing %u", g_samples, matrix->pos.z, left, right,
              fxTime, playing ? 1u : 0u);
    return true;
}

}  // namespace

bool PrepareJetpackRoleTest() {
    for (const auto* site : {&game::kRoleJetpackCheat, &game::kRoleJetpackTask}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    return true;
}

bool BeginJetpackRoleTest(void* player) {
    game::RequestModel(370, 0);
    game::LoadAllRequestedModels(false);
    auto* info = game::ModelInfo(370);
    if (!player || !info || !game::ModelClump(info)) {
        core::Log("jetpack roles: FAILED model preparation");
        return false;
    }
    g_requested = GetTickCount();
    reinterpret_cast<void(__cdecl*)()>(game::kRoleJetpackCheat.address)();
    core::Log("jetpack roles: requested native task; no task, pose or velocity writes");
    return true;
}

void DriveJetpackRolePad() {
    auto* pad = reinterpret_cast<uint8_t*>(game::kPlayerPad);
    const DWORD elapsed = g_started ? GetTickCount() - g_started : 0;
    const bool thrust = g_started && elapsed >= 2000 && elapsed < 11000;
    *reinterpret_cast<int16_t*>(pad + game::kRolePadThrust) = thrust ? 255 : 0;
    *reinterpret_cast<int16_t*>(pad + game::kPadLeftStickY) =
        elapsed >= 5000 && elapsed < 8000 ? -64 : elapsed >= 8000 && elapsed < 11000 ? 64 : 0;
}

int RunJetpackRoleTest(void* player) {
    void* task = Task(player);
    if (g_task && task != g_task) {
        core::Log("jetpack roles: FAILED native task removed or replaced");
        return -1;
    }
    if (!g_started) {
        auto* clump = task ? Field<game::RpClump*>(task, game::kRoleJetpackClump) : nullptr;
        auto* left = WeaponRoleFrame(clump, "jetball1");
        auto* right = WeaponRoleFrame(clump, "jetball2");
        auto* matrix = Field<const game::RwMatrix*>(player, game::kPlaceableMatrix);
        const void* first = task ? Field<void*>(task, game::kRoleJetpackFx) : nullptr;
        const void* second = task ? Field<void*>(task, game::kRoleJetpackFx + sizeof(void*)) :
                                    nullptr;
        const float time = task && first && second ?
            Field<float>(task, game::kRoleJetpackFxTime) : -1;
        if (!left || !right || !matrix || !std::isfinite(matrix->pos.z) || !first ||
            !second || !std::isfinite(time) || time < 0 || time > 1.01f) {
            if (GetTickCount() - g_requested > 30000) {
                core::Log("jetpack roles: FAILED task/clump/role frame preparation timed out");
                return -1;
            }
            return 0;
        }
        g_task = task;
        g_left = left;
        g_right = right;
        g_startZ = g_maxZ = matrix->pos.z;
        g_started = GetTickCount();
        core::Log("jetpack roles: READY native jetball1/jetball2 start-z %.6f", g_startZ);
    }
    const DWORD now = GetTickCount();
    if (now - g_sampled >= 100) {
        g_sampled = now;
        if (!Sample(player)) {
            core::Log("jetpack roles: FAILED nonfinite native sample");
            return -1;
        }
    }
    if (now - g_started < 14000) {
        return 0;
    }
    const bool pass = g_samples >= 50 && g_leftMoved >= 5 && g_rightMoved >= 5 &&
                      g_playingFx >= 10 && g_maxZ - g_startZ >= 3 && g_maxFxTime >= 0.99f;
    core::Log("jetpack roles: %s samples %u left-moved %u right-moved %u playing-fx %u "
              "start-z %.6f max-z %.6f max-fx-time %.6f", pass ? "PASSED" : "FAILED",
              g_samples, g_leftMoved, g_rightMoved, g_playingFx, g_startZ, g_maxZ, g_maxFxTime);
    return pass ? 1 : -1;
}

}  // namespace autotest
