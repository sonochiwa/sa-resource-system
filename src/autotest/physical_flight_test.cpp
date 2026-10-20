#include "autotest/physical_flight_test.h"

#include "autotest/aircraft_stage.h"
#include "core/log.h"
#include "game/audit_addresses.h"
#include "game/frontend.h"
#include "game/game_api.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"
#include "vehicle/vehicle_classes.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

namespace autotest {
namespace {

enum class Phase { kDisabled, kSettle, kFly, kDone };
Phase g_phase = Phase::kDisabled;
bool g_heli = false;
bool g_uiClose = false;
bool g_holdControls = false;
bool g_quitRequested = false;
DWORD g_wallStart = 0;
DWORD g_finished = 0;
uint32_t g_start = 0;
uint32_t g_sampled = 0;
uint32_t g_highSince = 0;
uint32_t g_highHeld = 0;
float g_origin[3] = {};
float g_gain = 0.0f;
float g_distance = 0.0f;
float g_speed = 0.0f;
float g_currentSpeed = 0.0f;
float g_throttle = 0.0f;
float g_health = 0.0f;
void* g_driver = nullptr;
constexpr uint32_t kSettleMs = 5000;
constexpr uint32_t kPlaneMs = 35000;
constexpr uint32_t kHeliMs = 20000;
constexpr DWORD kWallLimitMs = 120000;
constexpr DWORD kUiHoldMs = 120000;

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

uint32_t Now() {
    return *reinterpret_cast<const uint32_t*>(game::kGameTime);
}

const float* Position(uint8_t* aircraft) {
    const auto* matrix = Field<const uint8_t*>(aircraft, game::kPlaceableMatrix);
    return matrix ? reinterpret_cast<const float*>(matrix + game::kMatrixPosition) : nullptr;
}

void Finish(bool valid, const char* reason) {
    const bool passed = valid && g_gain >= 8.0f && g_highHeld >= 3000 && g_health > 0.0f &&
                        (g_heli || (g_distance > 150.0f && g_speed > 0.3f && g_throttle > 0.95f));
    core::Log("physical flight test: %s %s gain %.4f high-held-ms %u distance %.4f "
              "max-speed %.4f max-throttle %.4f min-health %.4f reason %s; "
              "native pad from ground; no flight velocity, damage, repair or save writes",
              passed ? "PASSED" : "FAILED", g_heli ? "heli" : "plane", g_gain, g_highHeld,
              g_distance, g_speed, g_throttle, g_health, reason);
    g_phase = Phase::kDone;
    g_finished = GetTickCount();
    g_holdControls = passed && g_uiClose;
    if (g_uiClose) {
        core::Log("physical flight test: awaiting UI close for at most 120 s");
        if (g_holdControls) {
            core::Log("physical flight test: native flight controls retained during UI hold");
        }
    } else {
        g_quitRequested = true;
        game::RequestQuit();
    }
}

bool Measure(uint8_t* aircraft) {
    const float* position = Position(aircraft);
    if (!position || Field<void*>(aircraft, game::kVehicleDriver) != g_driver) {
        return false;
    }
    const auto& speed = Field<float[3]>(aircraft, game::kPhysicalMoveSpeed);
    for (size_t i = 0; i < 3; ++i) {
        if (!std::isfinite(position[i]) || !std::isfinite(speed[i])) {
            return false;
        }
    }
    const float health = Field<float>(aircraft, game::kAuditCarHealth);
    const float throttle = g_heli ? -1.0f : Field<float>(aircraft, game::kPlaneThrottle);
    if (!std::isfinite(health) || health <= 0.0f || !std::isfinite(throttle)) {
        return false;
    }
    g_health = std::min(g_health, health);
    const float dx = position[0] - g_origin[0];
    const float dy = position[1] - g_origin[1];
    g_distance = std::max(g_distance, std::sqrt(dx * dx + dy * dy));
    g_currentSpeed = std::sqrt(speed[0] * speed[0] + speed[1] * speed[1]);
    g_speed = std::max(g_speed, g_currentSpeed);
    g_throttle = std::max(g_throttle, throttle);
    const float gain = position[2] - g_origin[2];
    g_gain = std::max(g_gain, gain);
    const uint32_t now = Now();
    if (gain >= 8.0f) {
        if (!g_highSince) {
            g_highSince = now;
        }
        g_highHeld = std::max(g_highHeld, now - g_highSince);
    } else {
        g_highSince = 0;
    }
    if (now - g_sampled >= 1000) {
        g_sampled = now;
        core::Log("physical flight test: sample elapsed %u position %.4f %.4f %.4f "
                  "speed %.4f %.4f %.4f gain %.4f high-held-ms %u throttle %.4f "
                  "health %.4f player-driver 1", now - g_start, position[0], position[1],
                  position[2], speed[0], speed[1], speed[2], gain, g_highHeld, throttle, health);
    }
    return true;
}

bool BeginFlight(uint8_t* aircraft) {
    const float* position = Position(aircraft);
    if (!position || !std::isfinite(AircraftGroundHeight())) {
        return false;
    }
    for (size_t i = 0; i < 3; ++i) {
        if (!std::isfinite(position[i])) {
            return false;
        }
    }
    if (position[2] < AircraftGroundHeight() ||
        position[2] - AircraftGroundHeight() > 3.5f) {
        return false;
    }
    std::copy_n(position, 3, g_origin);
    g_start = g_sampled = Now();
    g_phase = Phase::kFly;
    core::Log("physical flight test: ground baseline %.4f %.4f %.4f surface %.4f; "
              "held native throttle %u ms", g_origin[0], g_origin[1], g_origin[2],
              AircraftGroundHeight(), g_heli ? kHeliMs : kPlaneMs);
    return true;
}

}

bool PreparePhysicalFlightTest() {
    wchar_t flag[4] = {};
    const DWORD size = GetEnvironmentVariableW(L"RESOURCESYSTEM_PHYSICAL_FLIGHT_TEST", flag, 4);
    if (size == 0) {
        return true;
    }
    wchar_t drive[4] = {};
    if (size != 1 || flag[0] != L'1' ||
        GetEnvironmentVariableW(L"RESOURCESYSTEM_PHYSICAL_DRIVE_TEST", drive, 4) != 0) {
        core::Log("physical flight test: flag 1 required without a physical drive test");
        return false;
    }
    const DWORD closeSize = GetEnvironmentVariableW(
        L"RESOURCESYSTEM_PHYSICAL_FLIGHT_UI_CLOSE", flag, 4);
    if (closeSize != 0 && (closeSize != 1 || flag[0] != L'1')) {
        core::Log("physical flight test: UI close flag must be 1 or absent");
        return false;
    }
    g_uiClose = closeSize != 0;
    g_phase = Phase::kSettle;
    return true;
}

bool BeginPhysicalFlightTest(uint8_t* aircraft) {
    if (g_phase == Phase::kDisabled) {
        return true;
    }
    const int32_t model = Field<int16_t>(aircraft, game::kEntityModelIndex);
    void* info = game::ModelInfo(model);
    if (!info || !game::IsVehicleModel(info)) {
        return false;
    }
    const int32_t type = game::VehicleType(info);
    g_heli = type == static_cast<int32_t>(vehicle::VehicleClass::kHeli);
    g_throttle = g_heli ? -1.0f : 0.0f;
    if (!g_heli && type != static_cast<int32_t>(vehicle::VehicleClass::kPlane)) {
        core::Log("physical flight test: ordinary heli or plane required");
        return false;
    }
    g_start = Now();
    g_wallStart = GetTickCount();
    g_driver = Field<void*>(aircraft, game::kVehicleDriver);
    g_health = Field<float>(aircraft, game::kAuditCarHealth);
    core::Log("physical flight test: settle model %d native-type %d ground %.4f health %.4f",
              model, type, AircraftGroundHeight(), g_health);
    return true;
}

void DrivePhysicalFlightPad() {
    if (g_phase == Phase::kDisabled) {
        return;
    }
    auto* pad = reinterpret_cast<uint8_t*>(game::kPlayerPad);
    const bool fly = g_phase == Phase::kFly ||
                     (g_phase == Phase::kDone && g_holdControls && !g_quitRequested);
    Field<int16_t>(pad, game::kPadButtonCross) = fly ? 255 : 0;
    Field<int16_t>(pad, game::kPadButtonSquare) = 0;
    Field<int16_t>(pad, game::kPadLeftStickX) = 0;
    Field<int16_t>(pad, game::kPadLeftStickY) =
        fly && !g_heli && Now() - g_start >= 3000 && g_currentSpeed > 0.3f ? 35 : 0;
}

void RunPhysicalFlightTest(uint8_t* aircraft) {
    if (g_phase == Phase::kDisabled) {
        return;
    }
    if (g_phase == Phase::kDone) {
        if (!g_quitRequested && GetTickCount() - g_finished >= kUiHoldMs) {
            g_quitRequested = true;
            core::Log("physical flight test: UI hold ended; native quit requested");
            game::RequestQuit();
        }
        return;
    }
    if (GetTickCount() - g_wallStart > kWallLimitMs) {
        Finish(false, "wall timeout");
        return;
    }
    const uint32_t elapsed = Now() - g_start;
    if (g_phase == Phase::kSettle) {
        if (elapsed >= kSettleMs && !BeginFlight(aircraft)) {
            Finish(false, "ground baseline unavailable");
        }
    } else if (!Measure(aircraft)) {
        Finish(false, "invalid aircraft or driver");
    } else if (elapsed >= (g_heli ? kHeliMs : kPlaneMs)) {
        Finish(true, "measured");
    }
}

}
