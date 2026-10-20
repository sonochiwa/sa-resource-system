#include "autotest/aircraft_stage.h"

#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/audit_addresses.h"
#include "game/render_test_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>

namespace autotest {
namespace {

struct Vector {
    float x, y, z;
};

Vector g_position = {1480.0f, -2590.0f, 50.0f};
float g_ground = std::numeric_limits<float>::quiet_NaN();

}

bool StageAircraftPlayer() {
    for (const core::PatternSite* site :
         {&game::kFindPlayerPed, &game::kPedTeleport, &game::kLoadScene,
          &game::kLoadSceneCollision, &game::kFindGround3D, &game::kSetHeading}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    void* player = reinterpret_cast<void*(__cdecl*)(int32_t)>(game::kFindPlayerPed.address)(-1);
    if (!player) {
        return false;
    }
    g_position.z = 50.0f;
    using Teleport = void(__thiscall*)(void*, Vector, bool);
    const auto teleport = reinterpret_cast<Teleport>(game::kPedTeleport.address);
    teleport(player, g_position, false);
    using Load = void(__cdecl*)(const Vector&);
    reinterpret_cast<Load>(game::kLoadSceneCollision.address)(g_position);
    reinterpret_cast<Load>(game::kLoadScene.address)(g_position);
    bool found = false;
    using Ground = float(__cdecl*)(Vector, bool*, void**);
    g_ground = reinterpret_cast<Ground>(game::kFindGround3D.address)(g_position, &found, nullptr);
    if (!found || !std::isfinite(g_ground)) {
        core::Log("aircraft stage: FAILED no verified runway ground");
        return false;
    }
    g_position.z = g_ground + 2.0f;
    teleport(player, g_position, false);
    core::Log("aircraft stage: ground %.4f; initial position %.4f %.4f %.4f",
              g_ground, g_position.x, g_position.y, g_position.z);
    return true;
}

bool PlaceAircraftOnRunway(void* aircraft) {
    if (!aircraft || !std::isfinite(g_ground)) {
        return false;
    }
    auto** table = *static_cast<void***>(aircraft);
    using Teleport = void(__thiscall*)(void*, Vector, bool);
    reinterpret_cast<Teleport>(table[game::kEntityTeleportSlot])(aircraft, g_position, false);
    // The long airport runway extends east from the initial ground position.
    reinterpret_cast<void(__thiscall*)(void*, float)>(game::kSetHeading.address)(
        aircraft, -1.570796327f);
    core::Log("aircraft stage: native initial teleport and east heading; no flight speed set");
    return true;
}

float AircraftGroundHeight() {
    return g_ground;
}

}
