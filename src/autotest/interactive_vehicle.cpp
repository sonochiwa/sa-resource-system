#include "autotest/interactive_vehicle.h"

#include "autotest/aircraft_stage.h"
#include "autotest/rail_test.h"
#include "autotest/shop_ui_test.h"
#include "core/log.h"
#include "game/audit_addresses.h"
#include "game/game_api.h"
#include "game/render_test_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_damage_addresses.h"
#include "game/vehicle_test_addresses.h"
#include "registry/content_scan.h"
#include "vehicle/vehicle_classes.h"

#include <windows.h>

#include <cstring>

namespace autotest {
namespace {

char g_path[96] = "vehicles/elegy";
bool g_road = false;
vehicle::VehicleClass g_class = vehicle::VehicleClass::kAutomobile;

struct Vector {
    float x, y, z;
};

bool RoadClass(vehicle::VehicleClass type) {
    using Class = vehicle::VehicleClass;
    return type == Class::kAutomobile || type == Class::kMonsterTruck ||
           type == Class::kQuad || type == Class::kBike || type == Class::kBmx;
}

void StageRoad() {
    // The runway provides a straight approach without the Grove Street walls.
    // These calls are verified by PrepareSaveStart's content-scene preparation.
    Vector position = {1690.0f, -2590.0f, 50.0f};
    void* player = reinterpret_cast<void*(__cdecl*)(int32_t)>(game::kFindPlayerPed.address)(-1);
    using Teleport = void(__thiscall*)(void*, Vector, bool);
    const auto teleport = reinterpret_cast<Teleport>(game::kPedTeleport.address);
    teleport(player, position, false);
    reinterpret_cast<void(__cdecl*)(const Vector&)>(game::kLoadScene.address)(position);
    position.z = reinterpret_cast<float(__cdecl*)(float, float)>(game::kFindGroundZ.address)(
        position.x, position.y) + 1.0f;
    teleport(player, position, false);
    core::Log("interactive test: road staging %.4f %.4f %.4f", position.x, position.y,
              position.z);
}

}  // namespace

bool PrepareInteractiveVehicle() {
    if (!PrepareShopUiTest()) {
        return false;
    }
    char value[sizeof(g_path)] = {};
    const DWORD size = GetEnvironmentVariableA("RESOURCESYSTEM_INTERACTIVE_VEHICLE",
                                               value, sizeof(value));
    if (size == 0) {
        return true;
    }
    if (size >= sizeof(value)) {
        core::Log("interactive test: vehicle selector too long");
        return false;
    }
    for (DWORD i = 0; i < size; ++i) {
        const char c = value[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '/' || c == '_')) {
            core::Log("interactive test: invalid vehicle selector");
            return false;
        }
    }
    strcpy_s(g_path, value);
    g_road = true;
    return true;
}

uint8_t* SpawnInteractiveVehicle(int32_t& model) {
    const registry::Content* content = registry::ActiveContent();
    const registry::Asset* asset = content ? content->assets.FindByPath(g_path) : nullptr;
    if (!asset || asset->type != registry::AssetType::kVehicle ||
        !vehicle::ClassFromVehicleType(asset->vehicleType, g_class) ||
        (!RoadClass(g_class) && g_class != vehicle::VehicleClass::kHeli &&
         g_class != vehicle::VehicleClass::kPlane && g_class != vehicle::VehicleClass::kTrain)) {
        core::Log("interactive test: unsupported vehicle class: %s",
                  g_path);
        return nullptr;
    }
    model = asset->Id();
    void* info = game::ModelInfo(model);
    if (!info || !game::IsVehicleModel(info) ||
        game::VehicleType(info) != static_cast<int32_t>(g_class)) {
        core::Log("interactive test: native vehicle class mismatch: %s", g_path);
        return nullptr;
    }
    const bool aircraft = g_class == vehicle::VehicleClass::kHeli ||
                          g_class == vehicle::VehicleClass::kPlane;
    if (ShopUiTestEnabled() && (g_class != vehicle::VehicleClass::kAutomobile ||
                               std::strcmp(g_path, "vehicles/premier") != 0)) {
        core::Log("shop UI test: vehicles/premier selector required");
        return nullptr;
    }
    if (g_class == vehicle::VehicleClass::kTrain) {
        return SpawnRailTest(model);
    }
    if (aircraft && !StageAircraftPlayer()) {
        return nullptr;
    }
    if (ShopUiTestEnabled()) {
        if (!StageShopUiPlayer()) {
            return nullptr;
        }
    } else if (g_road && !aircraft) {
        StageRoad();
    }
    core::Log("interactive test: vehicle %s class %s native-type %d", g_path,
              asset->vehicleType.c_str(), game::VehicleType(info));
    const auto spawn = reinterpret_cast<uint8_t*(__cdecl*)(int32_t)>(game::kVehicleCheat.address);
    auto* spawned = spawn(model);
    if (ShopUiTestEnabled() && !StageShopUiCar(spawned)) {
        return nullptr;
    }
    return aircraft && !PlaceAircraftOnRunway(spawned) ? nullptr : spawned;
}

int32_t InteractiveBonnetStatus(uint8_t* car) {
    using Class = vehicle::VehicleClass;
    if (g_class == Class::kBike || g_class == Class::kBmx || g_class == Class::kTrain) {
        return -1;
    }
    return reinterpret_cast<int32_t(__thiscall*)(void*, int32_t)>(
        game::kDamageGetDoor.address)(car + game::kDamageManager, game::kDamageBonnet);
}

float InteractiveThrottle(uint8_t* car) {
    return g_class == vehicle::VehicleClass::kTrain ? RailTestThrottle(car) :
        *reinterpret_cast<const float*>(car + game::kVehicleGasPedal);
}

}  // namespace autotest
