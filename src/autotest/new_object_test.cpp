#include "autotest/new_object_test.h"

#include "autotest/object_fx_test.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/game_api.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"
#include "registry/content_scan.h"

#include <cmath>
#include <cstdint>

namespace autotest {
namespace {

// The test mod places the crate here (autotest\run-content.ps1).
constexpr const char* kCratePath = "objects/testmap/testcrate";
constexpr float kCrateX = 2498.0f;
constexpr float kCrateY = -1672.0f;
// The crate's collision box is 1.57 m high: the ground the game finds on it
// must stand clearly above the street beside it.
constexpr float kMinimumRise = 1.0f;
constexpr float kBesideOffset = 6.0f;
constexpr float kLandingTolerance = 0.5f;
// The player's root stands about a metre above his feet.
constexpr float kPedRootHeight = 1.0f;
constexpr float kDropHeight = 3.0f;
constexpr uint32_t kSettleMilliseconds = 1500;
constexpr uint32_t kFallMilliseconds = 2500;

struct Vector {
    float x, y, z;
};

using GroundFunction = float(__cdecl*)(float, float);
using PlayerPedFunction = uint8_t*(__cdecl*)(int32_t);
using PlayerCoorsFunction = Vector*(__cdecl*)(Vector*, int32_t);
using TeleportFunction = void(__thiscall*)(void*, Vector, bool);

enum class Step { kStart, kMeasure, kFall, kObserve, kDone };

Step g_step = Step::kStart;
uint32_t g_since = 0;
Vector g_start = {};
float g_groundOn = 0.0f;
float g_groundBeside = 0.0f;

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

uint32_t Now() {
    return *reinterpret_cast<const uint32_t*>(game::kGameTime);
}

uint8_t* Player() {
    return reinterpret_cast<PlayerPedFunction>(game::kFindPlayerPed.address)(-1);
}

void Teleport(const Vector& position) {
    uint8_t* player = Player();
    const auto* vtable = Field<const uintptr_t*>(player, 0);
    reinterpret_cast<TeleportFunction>(vtable[game::kEntityTeleportSlot])(player, position,
                                                                          false);
}

float PlayerHeight() {
    uint8_t* matrix = Field<uint8_t*>(Player(), game::kPlaceableMatrix);
    return reinterpret_cast<const Vector*>(matrix + game::kMatrixPosition)->z;
}

float Ground(float x, float y) {
    return reinterpret_cast<GroundFunction>(game::kFindGroundZ.address)(x, y);
}

void LogCollisionModel() {
    const registry::Content* content = registry::ActiveContent();
    const registry::Asset* asset = content ? content->assets.FindByPath(kCratePath) : nullptr;
    void* modelInfo = asset ? game::ModelInfo(asset->Id()) : nullptr;
    const uint8_t* colModel = modelInfo ? game::ModelColModel(modelInfo) : nullptr;
    if (!colModel) {
        core::Log("new object test: %s (model %d) has NO collision model", kCratePath,
                  asset ? asset->Id() : -1);
        return;
    }
    core::Log("new object test: %s (model %d) has a collision model from COL slot %u",
              kCratePath, asset->Id(), colModel[game::kColModelSlot]);
}

// The ground the game finds on the crate is its top; beside it the street.
void Measure() {
    g_groundOn = Ground(kCrateX, kCrateY);
    g_groundBeside = Ground(kCrateX + kBesideOffset, kCrateY);
    const bool collides = g_groundOn > g_groundBeside + kMinimumRise;
    core::Log("new object test: ground %.2f on the crate, %.2f beside it: %s", g_groundOn,
              g_groundBeside, collides ? "the crate collides" : "the crate DOES NOT COLLIDE");
}

void CheckLanding() {
    const float height = PlayerHeight();
    const float expected = g_groundOn + kPedRootHeight;
    const bool landed = g_groundOn > g_groundBeside + kMinimumRise &&
                        std::fabs(height - expected) < kLandingTolerance;
    core::Log("new object test: the player dropped onto the crate is at %.2f (on it: %.2f, "
              "on the street: %.2f): %s",
              height, expected, g_groundBeside + kPedRootHeight,
              landed ? "stands on the crate" : "DOES NOT STAND ON THE CRATE");
}

}  // namespace

bool PrepareNewObjectTest() {
    for (const core::PatternSite* site :
         {&game::kFindGroundZ, &game::kFindPlayerPed, &game::kFindPlayerCoors}) {
        if (!core::VerifyPattern(*site)) {
            core::Log("new object test: unexpected code, not started");
            return false;
        }
    }
    return PrepareObjectFxTest();
}

bool RunNewObjectTest(bool save) {
    switch (g_step) {
    case Step::kStart:
        LogCollisionModel();
        if (save) {
            Measure();
            g_step = BeginObjectFxTest() ? Step::kObserve : Step::kDone;
            return g_step == Step::kDone;
        }
        reinterpret_cast<PlayerCoorsFunction>(game::kFindPlayerCoors.address)(&g_start, -1);
        g_since = Now();
        g_step = Step::kMeasure;
        return false;
    case Step::kMeasure:
        if (Now() - g_since < kSettleMilliseconds) {
            return false;
        }
        Measure();
        Teleport({kCrateX, kCrateY, g_groundOn + kDropHeight});
        g_since = Now();
        g_step = Step::kFall;
        return false;
    case Step::kFall:
        if (Now() - g_since < kFallMilliseconds) {
            return false;
        }
        CheckLanding();
        Teleport(g_start);
        g_step = BeginObjectFxTest() ? Step::kObserve : Step::kDone;
        return g_step == Step::kDone;
    case Step::kObserve:
        if (RunObjectFxTest()) {
            g_step = Step::kDone;
            return true;
        }
        return false;
    case Step::kDone:
        return true;
    }
    return true;
}

}  // namespace autotest
