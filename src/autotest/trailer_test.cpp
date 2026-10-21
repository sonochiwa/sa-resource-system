#include "autotest/trailer_test.h"

#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/audit_addresses.h"
#include "game/frontend.h"
#include "game/game_api.h"
#include "game/test_addresses.h"
#include "game/trailer_test_addresses.h"
#include "game/vehicle_test_addresses.h"
#include "registry/content_scan.h"
#include "vehicle/vehicle_classes.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace autotest {
namespace {

char g_path[96] = {};
uint8_t* g_trailer = nullptr;
uint8_t* g_tractor = nullptr;
int32_t g_model = -1;
float g_origin[3] = {};
float g_distance = 0.0f;
float g_speed = 0.0f;
uint32_t g_samples = 0;
bool g_failed = false;
bool g_measuring = false;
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

bool Position(uint8_t* car, float (&position)[3]) {
    const auto* matrix = Field<const uint8_t*>(car, game::kPlaceableMatrix);
    if (!matrix) {
        return false;
    }
    const auto* source = reinterpret_cast<const float*>(matrix + game::kMatrixPosition);
    std::copy_n(source, 3, position);
    return std::all_of(std::begin(position), std::end(position),
                       [](float value) { return std::isfinite(value); });
}

bool Linked() {
    return Present(g_trailer) && Present(g_tractor) &&
           *reinterpret_cast<const uintptr_t*>(g_trailer) == game::kTrailerVtable &&
           Field<int16_t>(g_trailer, game::kEntityModelIndex) == g_model &&
           Field<void*>(g_trailer, game::kVehicleTractor) == g_tractor &&
           Field<void*>(g_tractor, game::kVehicleTrailer) == g_trailer;
}

void Fail(const char* reason) {
    if (!g_failed) {
        g_failed = true;
        core::Log("trailer test: FAILED %s", reason);
        game::RequestQuit();
    }
}

}  // namespace

bool PrepareTrailerTest() {
    const DWORD size = GetEnvironmentVariableA("RESOURCESYSTEM_PHYSICAL_TRAILER_TEST",
                                               g_path, sizeof(g_path));
    if (size == 0) {
        return true;
    }
    if (size >= sizeof(g_path) || std::strncmp(g_path, "vehicles/", 9) != 0) {
        return false;
    }
    for (DWORD i = 0; i < size; ++i) {
        const char c = g_path[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '/' || c == '_')) {
            return false;
        }
    }
    wchar_t drive[4] = {};
    if (GetEnvironmentVariableW(L"RESOURCESYSTEM_PHYSICAL_DRIVE_TEST", drive, 4) != 1 ||
        drive[0] != L'1') {
        core::Log("trailer test: physical drive flag 1 required");
        return false;
    }
    return core::VerifyPattern(game::kTrailerSetTowLink);
}

bool BeginTrailerTest(uint8_t* tractor) {
    if (!g_path[0]) {
        return true;
    }
    const registry::Content* content = registry::ActiveContent();
    const registry::Asset* asset = content ? content->assets.FindByPath(g_path) : nullptr;
    vehicle::VehicleClass type = vehicle::VehicleClass::kAutomobile;
    if (!asset || asset->type != registry::AssetType::kVehicle || asset->Id() < 0 ||
        !vehicle::ClassFromVehicleType(asset->vehicleType, type) ||
        type != vehicle::VehicleClass::kTrailer || !Present(tractor)) {
        return false;
    }
    g_model = asset->Id();
    void* info = game::ModelInfo(g_model);
    if (!info || !game::IsVehicleModel(info) ||
        game::VehicleType(info) != static_cast<int32_t>(type)) {
        return false;
    }
    g_tractor = tractor;
    g_trailer = reinterpret_cast<uint8_t*(__cdecl*)(int32_t)>(
        game::kVehicleCheat.address)(g_model);
    if (!Present(g_trailer) || !Present(g_tractor)) {
        return false;
    }
    const uintptr_t table = *reinterpret_cast<const uintptr_t*>(g_trailer);
    if (table != game::kTrailerVtable) {
        core::Log("trailer test: native spawner returned vtable 0x%08X; CTrailer required",
                  static_cast<unsigned>(table));
        return false;
    }
    Field<uint8_t>(g_trailer, game::kVehicleCreatedBy) = game::kMissionVehicle;
    using Tow = bool(__thiscall*)(void*, void*, bool);
    if (!reinterpret_cast<Tow>(game::kTrailerSetTowLink.address)(g_trailer, tractor, true) ||
        !Linked() || !Position(g_trailer, g_origin)) {
        return false;
    }
    core::Log("trailer test: READY %s model %d native-type %d at %.4f %.4f %.4f; "
              "native tow placement before measurement", g_path, g_model,
              game::VehicleType(info), g_origin[0], g_origin[1], g_origin[2]);
    return true;
}

bool BeginTrailerMeasurement() {
    if (!g_path[0]) {
        return true;
    }
    if (g_failed || !Linked() || !Position(g_trailer, g_origin) ||
        std::abs(Field<float[3]>(g_trailer, game::kPhysicalMoveSpeed)[2]) > 0.05f) {
        return false;
    }
    g_measuring = true;
    core::Log("trailer test: measurement started at %.4f %.4f %.4f after native settling",
              g_origin[0], g_origin[1], g_origin[2]);
    return true;
}

void RunTrailerTest(uint8_t* tractor) {
    if (!g_path[0] || g_failed) {
        return;
    }
    float position[3] = {};
    if (tractor != g_tractor || !Linked() || !Position(g_trailer, position)) {
        Fail("native tow link or vehicle lost");
        return;
    }
    const auto& speed = Field<float[3]>(g_trailer, game::kPhysicalMoveSpeed);
    const float health = Field<float>(g_trailer, game::kAuditCarHealth);
    if (!std::isfinite(health) || health <= 0.0f ||
        !std::all_of(std::begin(speed), std::end(speed),
                     [](float value) { return std::isfinite(value); }) ||
        (g_measuring && std::abs(position[2] - g_origin[2]) > 5.0f)) {
        Fail("invalid trailer physics state");
        return;
    }
    if (!g_measuring) {
        return;
    }
    const float dx = position[0] - g_origin[0];
    const float dy = position[1] - g_origin[1];
    g_distance = std::max(g_distance, std::sqrt(dx * dx + dy * dy));
    g_speed = std::max(g_speed, std::sqrt(speed[0] * speed[0] + speed[1] * speed[1]));
    ++g_samples;
    const DWORD now = GetTickCount();
    if (now - g_sampled >= 1000) {
        g_sampled = now;
        core::Log("trailer test: sample model %d position %.4f %.4f %.4f health %.4f "
                  "speed %.4f %.4f %.4f linked 1", g_model, position[0], position[1],
                  position[2], health, speed[0], speed[1], speed[2]);
    }
}

bool FinishTrailerTest() {
    if (!g_path[0]) {
        return true;
    }
    const bool passed = !g_failed && g_measuring && Linked() && g_samples > 0 &&
                        g_distance > 5.0f && g_speed > 0.05f;
    core::Log("trailer test: %s distance %.4f max-speed %.4f samples %u; "
              "native coupling and pad-driven motion, no simulation-time pose writes",
              passed ? "PASSED" : "FAILED", g_distance, g_speed, g_samples);
    return passed;
}

}  // namespace autotest
