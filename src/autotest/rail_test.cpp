#include "autotest/rail_test.h"

#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/audit_addresses.h"
#include "game/frontend.h"
#include "game/game_api.h"
#include "game/rail_test_addresses.h"
#include "game/render_test_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"
#include "vehicle/vehicle_classes.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <limits>

namespace autotest {
namespace {

struct Vector {
    float x, y, z;
};

bool g_enabled = false;
bool g_failed = false;
uint8_t* g_cars[std::size(game::kFreightFormation)] = {};
int32_t g_track = -1;
float g_origin = 0.0f;
float g_distance = 0.0f;
uint32_t g_samples = 0;
DWORD g_sampled = 0;

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

bool Present(uint8_t* car) {
    struct Pool {
        uint8_t* objects;
        uint8_t* byteMap;
        int32_t size;
    };
    const auto* pool = *reinterpret_cast<const Pool* const*>(game::kVehiclePool);
    if (!car || !pool || !pool->objects || !pool->byteMap || pool->size <= 0) {
        return false;
    }
    const uintptr_t start = reinterpret_cast<uintptr_t>(pool->objects);
    const uintptr_t pointer = reinterpret_cast<uintptr_t>(car);
    if (pointer < start || (pointer - start) % game::kVehiclePoolElementSize != 0) {
        return false;
    }
    const size_t index = (pointer - start) / game::kVehiclePoolElementSize;
    return index < static_cast<size_t>(pool->size) && (pool->byteMap[index] & 0x80) == 0;
}

bool Formation() {
    for (size_t i = 0; i < std::size(g_cars); ++i) {
        uint8_t* car = g_cars[i];
        if (!Present(car) || *reinterpret_cast<const uintptr_t*>(car) != game::kTrainVtable ||
            Field<int16_t>(car, game::kEntityModelIndex) != game::kFreightFormation[i] ||
            Field<int8_t>(car, game::kTrainTrackId) != g_track ||
            (Field<uint16_t>(car, game::kTrainFlags) & game::kTrainOffRails) != 0 ||
            Field<void*>(car, game::kTrainPrevious) != (i ? g_cars[i - 1] : nullptr) ||
            Field<void*>(car, game::kTrainNext) !=
                (i + 1 < std::size(g_cars) ? g_cars[i + 1] : nullptr)) {
            return false;
        }
        const auto* matrix = Field<const uint8_t*>(car, game::kPlaceableMatrix);
        const float health = Field<float>(car, game::kAuditCarHealth);
        if (!matrix || !std::isfinite(health) || health <= 0.0f) {
            return false;
        }
        const auto* position = reinterpret_cast<const float*>(matrix + game::kMatrixPosition);
        if (!std::all_of(position, position + 3,
                         [](float value) { return std::isfinite(value); })) {
            return false;
        }
    }
    return true;
}

bool LoadFormation() {
    const auto* native = reinterpret_cast<const int32_t*>(game::kTrainFormations);
    for (size_t i = 0; i < game::kTrainFormationSlots; ++i) {
        const int32_t expected = i < std::size(game::kFreightFormation) ?
                                    game::kFreightFormation[i] : 0;
        if (native[i] != expected) {
            return false;
        }
    }
    for (const int32_t model : game::kFreightFormation) {
        void* info = game::ModelInfo(model);
        if (!info || !game::IsVehicleModel(info) ||
            game::VehicleType(info) != static_cast<int32_t>(vehicle::VehicleClass::kTrain)) {
            return false;
        }
        game::RequestModel(model, 2);
    }
    game::LoadAllRequestedModels(false);
    for (const int32_t model : game::kFreightFormation) {
        if (!game::ModelClump(game::ModelInfo(model))) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool PrepareRailTest() {
    wchar_t flag[4] = {};
    const DWORD length = GetEnvironmentVariableW(L"RESOURCESYSTEM_PHYSICAL_RAIL_TEST", flag, 4);
    if (!length) {
        return true;
    }
    wchar_t drive[4] = {};
    if (length != 1 || flag[0] != L'1' ||
        GetEnvironmentVariableW(L"RESOURCESYSTEM_PHYSICAL_DRIVE_TEST", drive, 4) != 1 ||
        drive[0] != L'1') {
        return false;
    }
    for (const auto* site : {&game::kCreateMissionTrain, &game::kClosestTrainNode,
             &game::kFindPlayerPed, &game::kPedTeleport, &game::kLoadScene}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    g_enabled = true;
    return true;
}

uint8_t* SpawnRailTest(int32_t model) {
    if (!g_enabled || model != game::kFreightFormation[0] || !LoadFormation()) {
        return nullptr;
    }
    const Vector position = {1741.0f, -1954.0f, 15.0f};
    void* player = reinterpret_cast<void*(__cdecl*)(int32_t)>(game::kFindPlayerPed.address)(-1);
    if (!player) {
        return nullptr;
    }
    using Teleport = void(__thiscall*)(void*, Vector, bool);
    reinterpret_cast<Teleport>(game::kPedTeleport.address)(player, position, false);
    reinterpret_cast<void(__cdecl*)(const Vector&)>(game::kLoadScene.address)(position);
    using Closest = int32_t(__cdecl*)(Vector, int32_t*);
    const int32_t node = reinterpret_cast<Closest>(game::kClosestTrainNode.address)(
        position, &g_track);
    const auto* counts = reinterpret_cast<const int32_t*>(game::kTrainTrackCounts);
    const auto* nodes = reinterpret_cast<const void* const*>(game::kTrainTrackNodes);
    if (g_track < 0 || static_cast<size_t>(g_track) >= game::kTrainTrackCount ||
        node < 0 || node >= counts[g_track] || !nodes[g_track]) {
        return nullptr;
    }
    uint8_t* last = nullptr;
    using Create = void(__cdecl*)(Vector, bool, uint32_t, uint8_t**, uint8_t**,
                                  int32_t, int32_t, bool);
    reinterpret_cast<Create>(game::kCreateMissionTrain.address)(
        position, true, 0, &g_cars[0], &last, node, g_track, true);
    for (size_t i = 0; i < std::size(g_cars); ++i) {
        if (!Present(g_cars[i])) {
            return nullptr;
        }
        if (i + 1 < std::size(g_cars)) {
            g_cars[i + 1] = Field<uint8_t*>(g_cars[i], game::kTrainNext);
        }
    }
    if (last != g_cars[std::size(g_cars) - 1] || !Formation()) {
        return nullptr;
    }
    g_origin = Field<float>(g_cars[0], game::kTrainRailDistance);
    if (!std::isfinite(g_origin)) {
        return nullptr;
    }
    core::Log("rail test: READY model %d carriages %u track %d node %d distance %.4f; "
              "native mission formation, no speed or post-creation pose writes",
              model, static_cast<unsigned>(std::size(g_cars)), g_track, node, g_origin);
    return g_cars[0];
}

float RailTestThrottle(uint8_t* train) {
    return Field<float>(train, game::kTrainGas) / 255.0f;
}

void RunRailTest(uint8_t* train) {
    if (!g_enabled || g_failed) {
        return;
    }
    const bool valid = train == g_cars[0] && Formation();
    const float missing = std::numeric_limits<float>::quiet_NaN();
    const float distance = valid ? Field<float>(train, game::kTrainRailDistance) : missing;
    const float speed = valid ? Field<float>(train, game::kTrainSpeed) : missing;
    const auto* lengths = reinterpret_cast<const float*>(game::kTrainTrackLengths);
    const float total = g_track >= 0 && static_cast<size_t>(g_track) < game::kTrainTrackCount ?
                            lengths[g_track] : missing;
    const float delta = std::abs(distance - g_origin);
    if (train != g_cars[0] || !std::isfinite(distance) || !std::isfinite(speed) ||
        !std::isfinite(total) || total <= 0.0f || delta > total) {
        g_failed = true;
        core::Log("rail test: FAILED invalid formation or track state");
        game::RequestQuit();
        return;
    }
    g_distance = std::max(g_distance, std::min(delta, total - delta));
    ++g_samples;
    if (GetTickCount() - g_sampled >= 1000) {
        g_sampled = GetTickCount();
        core::Log("rail test: sample track %d distance %.4f speed %.4f gas %.4f "
                  "linked 5 on-rails 1", g_track, distance, speed, RailTestThrottle(train));
    }
}

bool FinishRailTest() {
    if (!g_enabled) {
        return true;
    }
    const bool passed = !g_failed && Formation() && g_samples > 0 && g_distance > 5.0f;
    core::Log("rail test: %s distance %.4f samples %u; native formation and held pad",
              passed ? "PASSED" : "FAILED", g_distance, g_samples);
    return passed;
}

}  // namespace autotest
