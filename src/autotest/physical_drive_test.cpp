#include "autotest/physical_drive_test.h"

#include "autotest/interactive_vehicle.h"
#include "autotest/rail_test.h"
#include "autotest/trailer_test.h"
#include "core/log.h"
#include "game/audit_addresses.h"
#include "game/frontend.h"
#include "game/game_api.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

namespace autotest {
namespace {

enum class Phase { kDisabled, kSettle, kDrive, kCoast, kDone };
Phase g_phase = Phase::kDisabled;
DWORD g_wallStart = 0;
uint32_t g_start = 0;
float g_origin[3] = {};
float g_health = 0.0f;
float g_distance = 0.0f;
float g_speed = 0.0f;
float g_throttle = 0.0f;
void* g_driver = nullptr;
constexpr uint32_t kSettleMs = 3000;
uint32_t g_driveMs = 20000;
constexpr uint32_t kCoastMs = 3000;
constexpr DWORD kWallLimitMs = 90000;

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

uint32_t Now() {
    return *reinterpret_cast<const uint32_t*>(game::kGameTime);
}

void Finish(bool measured) {
    const bool trailer = FinishTrailerTest();
    const bool rail = FinishRailTest();
    const bool passed = measured && trailer && rail && g_distance > 5.0f && g_speed > 0.05f &&
                        g_throttle > 0.5f;
    core::Log("physical drive test: %s distance %.4f max-speed %.4f max-gas %.4f; "
              "no velocity, damage, repair or save writes; impact/shop not asserted",
              passed ? "PASSED" : "FAILED", g_distance, g_speed, g_throttle);
    g_phase = Phase::kDone;
    game::RequestQuit();
}

bool Measure(uint8_t* car) {
    const auto* matrix = Field<const uint8_t*>(car, game::kPlaceableMatrix);
    if (!matrix || Field<void*>(car, game::kVehicleDriver) != g_driver) {
        return false;
    }
    const auto* position = reinterpret_cast<const float*>(matrix + game::kMatrixPosition);
    const auto& speed = Field<float[3]>(car, game::kPhysicalMoveSpeed);
    const float health = Field<float>(car, game::kAuditCarHealth);
    const float gas = InteractiveThrottle(car);
    for (size_t i = 0; i < 3; ++i) {
        if (!std::isfinite(position[i]) || !std::isfinite(speed[i])) {
            return false;
        }
    }
    if (!std::isfinite(health) || !std::isfinite(gas)) {
        return false;
    }
    const float dx = position[0] - g_origin[0];
    const float dy = position[1] - g_origin[1];
    g_distance = std::max(g_distance, std::sqrt(dx * dx + dy * dy));
    g_speed = std::max(g_speed, std::sqrt(speed[0] * speed[0] + speed[1] * speed[1]));
    g_throttle = std::max(g_throttle, gas);
    g_health = std::min(g_health, health);
    return true;
}

}  // namespace

bool PreparePhysicalDriveTest() {
    wchar_t flag[4] = {};
    const DWORD size = GetEnvironmentVariableW(L"RESOURCESYSTEM_PHYSICAL_DRIVE_TEST", flag, 4);
    if (size == 0) {
        return true;
    }
    if (size != 1 || flag[0] != L'1') {
        core::Log("physical drive test: invalid flag; interactive scene not started");
        return false;
    }
    wchar_t seconds[4] = {};
    const DWORD length = GetEnvironmentVariableW(L"RESOURCESYSTEM_PHYSICAL_DRIVE_SECONDS",
                                                 seconds, 4);
    if (length != 0) {
        uint32_t count = 0;
        if (length > 2) {
            return false;
        }
        for (DWORD i = 0; i < length; ++i) {
            if (seconds[i] < L'0' || seconds[i] > L'9') {
                return false;
            }
            count = count * 10 + seconds[i] - L'0';
        }
        if (count < 1 || count > 20) {
            return false;
        }
        g_driveMs = count * 1000;
    }
    g_phase = Phase::kSettle;
    return true;
}

void BeginPhysicalDriveTest(uint8_t* car) {
    if (g_phase != Phase::kSettle) {
        return;
    }
    g_start = Now();
    g_wallStart = GetTickCount();
    g_health = Field<float>(car, game::kAuditCarHealth);
    g_driver = Field<void*>(car, game::kVehicleDriver);
    core::Log("physical drive test: settle; initial health %.4f; native held throttle %u ms",
              g_health, g_driveMs);
}

void DrivePhysicalTestPad() {
    if (g_phase != Phase::kDrive && g_phase != Phase::kCoast) {
        return;
    }
    auto* pad = reinterpret_cast<uint8_t*>(game::kPlayerPad);
    Field<int16_t>(pad, game::kPadButtonCross) = g_phase == Phase::kDrive ? 255 : 0;
    Field<int16_t>(pad, game::kPadButtonSquare) = 0;
    Field<int16_t>(pad, game::kPadLeftStickX) = 0;
    Field<int16_t>(pad, game::kPadLeftStickY) = 0;
}

void RunPhysicalDriveTest(uint8_t* car) {
    if (g_phase == Phase::kDisabled || g_phase == Phase::kDone) {
        return;
    }
    if (GetTickCount() - g_wallStart > kWallLimitMs) {
        Finish(false);
        return;
    }
    const uint32_t elapsed = Now() - g_start;
    if (g_phase == Phase::kSettle) {
        if (elapsed < kSettleMs) {
            return;
        }
        const auto* matrix = Field<const uint8_t*>(car, game::kPlaceableMatrix);
        if (!matrix) {
            Finish(false);
            return;
        }
        const auto* position = reinterpret_cast<const float*>(matrix + game::kMatrixPosition);
        std::copy_n(position, 3, g_origin);
        if (!BeginTrailerMeasurement()) {
            Finish(false);
            return;
        }
        g_start = Now();
        g_phase = Phase::kDrive;
        core::Log("physical drive test: throttle started at %.4f %.4f %.4f",
                  g_origin[0], g_origin[1], g_origin[2]);
    } else if (!Measure(car)) {
        Finish(false);
    } else if (g_phase == Phase::kDrive && elapsed >= g_driveMs) {
        g_start = Now();
        g_phase = Phase::kCoast;
        core::Log("physical drive test: throttle released; minimum health %.4f", g_health);
    } else if (g_phase == Phase::kCoast && elapsed >= kCoastMs) {
        Finish(true);
    }
}

}  // namespace autotest
