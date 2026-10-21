#include "autotest/shop_ui_test.h"

#include "autotest/upgrade_test.h"
#include "core/log.h"
#include "game/audit_addresses.h"
#include "game/render_test_addresses.h"
#include "game/shop_ui_test_addresses.h"
#include "game/test_addresses.h"

#include <windows.h>

#include <cmath>
#include <cstring>
#include <sstream>

namespace autotest {
namespace {

bool g_enabled = false;
bool g_baseline = false;
int32_t g_money = 0;
float g_floor = 0.0f;

struct Vector {
    float x, y, z;
};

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
    return g_enabled;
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
