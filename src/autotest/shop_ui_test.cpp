#include "autotest/shop_ui_test.h"

#include "autotest/shop_menu_test.h"
#include "autotest/upgrade_test.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/audit_addresses.h"
#include "game/render_test_addresses.h"
#include "game/shop_ui_test_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <sstream>

namespace autotest {
namespace {

bool g_enabled = false;
bool g_fixture = false;
bool g_baseline = false;
int32_t g_money = 0;
float g_floor = 0.0f;
int16_t g_garage = -1;

struct Vector {
    float x, y, z;
};

Vector g_center = {};
float g_heading = 0.0f;

template <typename T>
const T& Field(const void* object, size_t offset) {
    return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(object) + offset);
}

bool LogGarage() {
    const int32_t count = *reinterpret_cast<const int32_t*>(game::kShopTestGarageCount);
    if (count <= 0 || count > game::kShopTestMaximumGarages) {
        return false;
    }
    bool found = false;
    for (int32_t i = 0; i < count; ++i) {
        const auto* garage = reinterpret_cast<const uint8_t*>(game::kShopTestGarages) +
                             i * game::kShopTestGarageSize;
        const auto type = Field<uint8_t>(garage, game::kShopTestGarageType);
        const auto original = Field<uint8_t>(garage, game::kShopTestGarageOriginalType);
        const auto& position = *reinterpret_cast<const Vector*>(garage);
        if ((type != game::kShopTestTransfender && original != game::kShopTestTransfender) ||
            !std::isfinite(position.x) || !std::isfinite(position.y) ||
            !std::isfinite(position.z) || std::fabs(position.x - 1041.0f) > 60.0f ||
            std::fabs(position.y + 1040.0f) > 60.0f) {
            continue;
        }
        char name[9] = {};
        std::memcpy(name, garage + game::kShopTestGarageName, sizeof(name) - 1);
        core::Log("shop UI test: garage %d name %.8s type %u original %u door %u flags %u "
                  "origin %.4f %.4f %.4f", i, name, type, original,
                  Field<uint8_t>(garage, game::kShopTestGarageDoor),
                  Field<uint8_t>(garage, game::kShopTestGarageFlags), position.x, position.y,
                  position.z);
        g_floor = position.z;
        const auto& axisA = Field<float[2]>(garage, game::kShopTestGarageAxisA);
        const auto& axisB = Field<float[2]>(garage, game::kShopTestGarageAxisB);
        const float width = Field<float>(garage, game::kShopTestGarageWidth);
        const float depth = Field<float>(garage, game::kShopTestGarageDepth);
        if (!std::isfinite(width) || !std::isfinite(depth) || width < 4.0f ||
            width > 64.0f || depth < 4.0f || depth > 64.0f) {
            core::Log("shop UI test: FAILED invalid garage bounds %.4f %.4f", width, depth);
            return false;
        }
        const float across = std::min(width * 0.5f, 3.0f);
        const float inward = std::min(depth * 0.5f, 6.0f);
        g_center = {position.x + axisA[0] * across + axisB[0] * inward,
                    position.y + axisA[1] * across + axisB[1] * inward,
                    g_floor + 1.0f};
        g_heading = std::atan2(-axisB[0], axisB[1]);
        core::Log("shop UI test: garage extent %.4f %.4f axes %.4f %.4f %.4f %.4f",
                  width, depth, axisA[0], axisA[1], axisB[0], axisB[1]);
        g_garage = static_cast<int16_t>(i);
        found = true;
    }
    return found;
}

}  // namespace

bool PrepareShopUiTest() {
    char flag[4] = {};
    const DWORD size = GetEnvironmentVariableA("RESOURCESYSTEM_SHOP_UI_TEST", flag, 4);
    if (size == 0) {
        return true;
    }
    g_enabled = size == 1 && flag[0] == '1';
    if (!g_enabled) {
        core::Log("shop UI test: explicit flag 1 required");
    }
    char fixture[4] = {};
    const DWORD fixtureSize = GetEnvironmentVariableA("RESOURCESYSTEM_SHOP_UI_FIXTURE",
                                                      fixture, 4);
    if (fixtureSize != 0) {
        if (fixtureSize != 1 || fixture[0] != '1' || !g_enabled) {
            return false;
        }
        for (const core::PatternSite* site : {&game::kShopTestActivateGarage,
                                              &game::kShopTestActivateGarageBody,
                                              &game::kShopTestContainsPoint,
                                              &game::kAutomobileTeleport,
                                              &game::kSetHeading}) {
            if (!core::VerifyPattern(*site)) {
                return false;
            }
        }
        g_fixture = true;
    }
    return g_enabled && PrepareShopMenuTest(g_fixture);
}

bool ShopUiTestEnabled() {
    return g_enabled;
}

bool StageShopUiPlayer() {
    if (!g_enabled) {
        return true;
    }
    void* player = reinterpret_cast<void*(__cdecl*)(int32_t)>(game::kFindPlayerPed.address)(-1);
    const auto* info = reinterpret_cast<const uint8_t*>(game::kShopTestPlayerInfo);
    if (!player || Field<const void*>(info, 0) != player || !LogGarage()) {
        core::Log("shop UI test: native player/Los Santos TransFender not found");
        return false;
    }
    // The road outside the garage permits entry through the game's normal script.
    Vector position = {1041.0f, -1040.0f, g_floor + 1.0f};
    using Teleport = void(__thiscall*)(void*, Vector, bool);
    const auto teleport = reinterpret_cast<Teleport>(game::kPedTeleport.address);
    teleport(player, position, false);
    reinterpret_cast<void(__cdecl*)(const Vector&)>(game::kLoadScene.address)(position);
    // FindGroundZ can select the lower street under this elevated shop approach.
    // The garage's native floor keeps the initial spawn above that lower surface.
    core::Log("shop UI test: staged outside; no garage, shop, money or upgrade writes");
    return true;
}

bool StageShopUiCar(uint8_t* car) {
    if (!g_enabled || !g_fixture) {
        return true;
    }
    if (!car || g_garage < 0 || !std::isfinite(g_center.x) ||
        !std::isfinite(g_center.y) || !std::isfinite(g_center.z)) {
        return false;
    }
    auto* garage = reinterpret_cast<uint8_t*>(game::kShopTestGarages) +
                   g_garage * game::kShopTestGarageSize;
    using Contains = bool(__thiscall*)(void*, Vector);
    if (!reinterpret_cast<Contains>(game::kShopTestContainsPoint.address)(garage, g_center)) {
        return false;
    }
    reinterpret_cast<void(__cdecl*)(int16_t)>(game::kShopTestActivateGarage.address)(g_garage);
    if ((Field<uint8_t>(garage, game::kShopTestGarageFlags) & 2) != 0) {
        return false;
    }
    using Teleport = void(__thiscall*)(void*, Vector, bool);
    reinterpret_cast<Teleport>(game::kAutomobileTeleport.address)(car, g_center, false);
    reinterpret_cast<void(__thiscall*)(void*, float)>(game::kSetHeading.address)(car, g_heading);
    core::Log("shop UI test: fixture native activation and initial car placement inside "
              "garage %d at %.4f %.4f %.4f; flags %u; no purchase or wallet writes",
              g_garage, g_center.x, g_center.y, g_center.z,
              Field<uint8_t>(garage, game::kShopTestGarageFlags));
    return true;
}

void LogShopUiTest(uint8_t* car) {
    if (!g_enabled) {
        return;
    }
    const auto* info = reinterpret_cast<const uint8_t*>(game::kShopTestPlayerInfo);
    const int32_t money = Field<int32_t>(info, game::kShopTestPlayerMoney);
    if (!g_baseline) {
        g_baseline = true;
        g_money = money;
    }
    std::ostringstream parts;
    for (const int32_t id : FittedUpgrades(car)) {
        parts << id << ',';
    }
    core::Log("shop UI test: money %d baseline %d delta %lld fitted [%s] area %u",
              money, g_money, static_cast<long long>(money) - g_money, parts.str().c_str(),
              static_cast<unsigned>(*reinterpret_cast<const int32_t*>(game::kCurrentArea)));
}

}  // namespace autotest
