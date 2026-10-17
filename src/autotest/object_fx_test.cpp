#include "autotest/object_fx_test.h"

#include "autotest/screenshot.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/game_api.h"
#include "game/object_fx_test_addresses.h"
#include "game/render_test_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_damage_addresses.h"
#include "game/vehicle_test_addresses.h"
#include "registry/content_scan.h"

#include <windows.h>

#include <cmath>
#include <initializer_list>
#include <string>

namespace autotest {
namespace {

struct Sample {
    bool valid = false;
    float uv = 0;
    float time = 0;
};

bool g_enabled = false;
bool g_failed = false;
uint32_t g_since = 0;
uint32_t g_started = 0;
int g_stage = 0;
int32_t g_model = -1;
Sample g_previous;
std::wstring g_shots;

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

uint32_t Now() {
    return *reinterpret_cast<const uint32_t*>(game::kGameTime);
}

Sample ReadSample() {
    auto* item = *reinterpret_cast<uint8_t**>(game::kObjectFxListHead);
    for (unsigned visited = 0; item && visited < 10000; ++visited) {
        auto* entity = Field<uint8_t*>(item, game::kObjectFxEntity);
        auto* system = Field<uint8_t*>(item, game::kObjectFxSystem);
        item = Field<uint8_t*>(item, game::kObjectFxNext);
        if (!entity || !system || Field<int16_t>(entity, game::kEntityModelIndex) != g_model) {
            continue;
        }
        auto* atomic = Field<game::RpAtomic*>(entity, game::kEntityRwObject);
        if (!atomic || atomic->object.type != game::kObjectAtomicType ||
            !atomic->geometry || atomic->geometry->matList.numMaterials != 1) {
            return {};
        }
        auto* material = atomic->geometry->matList.materials[0];
        const int32_t offset = *reinterpret_cast<const int32_t*>(game::kObjectUvMaterialOffset);
        using Exists = int32_t(__cdecl*)(const game::RpMaterial*);
        if (!material || offset <= 0 || offset > 4096 ||
            !reinterpret_cast<Exists>(game::kObjectUvExists.address)(material)) {
            return {};
        }
        const auto* matrix = Field<game::RwMatrix*>(material, static_cast<size_t>(offset));
        const float time = Field<float>(system, game::kObjectFxCurrentTime);
        if (!matrix || Field<uint8_t>(system, game::kObjectFxPlayStatus) != 0 ||
            !std::isfinite(matrix->pos.x) || !std::isfinite(time)) {
            return {};
        }
        return {true, matrix->pos.x, time};
    }
    return {};
}

void Camera() {
    const game::RwV3d target = {2498.0f, -1672.0f, 14.36f};
    const game::RwV3d source = {2504.0f, -1678.0f, 17.0f};
    const game::RwV3d up = {0, 0, 1};
    using Fixed = void(__thiscall*)(void*, const game::RwV3d&, const game::RwV3d&);
    using Control = void(__thiscall*)(void*, const game::RwV3d&, int32_t, int32_t);
    auto* camera = reinterpret_cast<void*>(game::kTheCamera);
    reinterpret_cast<Fixed>(game::kSetCamPositionForFixedMode.address)(camera, source, up);
    reinterpret_cast<Control>(game::kTakeControlNoEntity.address)(
        camera, target, game::kSwitchJumpCut, game::kCameraOwnerScript);
}

bool Finish() {
    reinterpret_cast<void(__thiscall*)(void*)>(game::kDamageRestoreCamera.address)(
        reinterpret_cast<void*>(game::kTheCamera));
    core::Log("object fx: all samples %s", g_failed ? "FAILED" : "PASS");
    return true;
}

void Assess(const Sample& sample) {
    const float uvDelta = std::fabs(sample.uv - g_previous.uv);
    const float timeDelta = std::fabs(sample.time - g_previous.time);
    const bool moved = g_stage == 0 || (uvDelta > 0.05f && timeDelta > 0.05f);
    core::Log("object fx: sample %d %s model %d uv %.6f fx-time %.6f elapsed %u",
              g_stage, moved ? "PASS" : "FAILED", g_model, sample.uv, sample.time,
              Now() - g_started);
    g_failed = g_failed || !moved;
    if (!g_shots.empty()) {
        g_failed = !SaveBackBuffer(g_shots + L"/" + std::to_wstring(g_stage) + L".png") ||
                   g_failed;
    }
    g_previous = sample;
    ++g_stage;
    g_since = Now();
}

}  // namespace

bool PrepareObjectFxTest() {
    wchar_t enabled[8] = {};
    const auto length = GetEnvironmentVariableW(L"RESOURCESYSTEM_OBJECT_FX_TEST", enabled, 8);
    if (!length) {
        return true;
    }
    if (length != 1 || enabled[0] != L'1') {
        return false;
    }
    wchar_t shots[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"RESOURCESYSTEM_OBJECT_FX_SHOTS", shots, MAX_PATH) >= MAX_PATH) {
        return false;
    }
    for (const auto* site : {&game::kObjectCreateEntityFx, &game::kObjectUvExists,
             &game::kSetCamPositionForFixedMode, &game::kTakeControlNoEntity,
             &game::kDamageRestoreCamera}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    g_shots = shots;
    g_enabled = true;
    return true;
}

bool BeginObjectFxTest() {
    if (!g_enabled) {
        return false;
    }
    const auto* content = registry::ActiveContent();
    const auto* asset = content ? content->assets.FindByPath("objects/testmap/testcrate") : nullptr;
    g_model = asset ? asset->Id() : -1;
    g_started = g_since = Now();
    g_stage = 0;
    g_failed = g_model < 0;
    g_previous = {};
    return true;
}

bool RunObjectFxTest() {
    Camera();
    if (Now() - g_started > 15000) {
        g_failed = true;
        core::Log("object fx: FAILED no live animated material and playing entity FX");
        return Finish();
    }
    if (Now() - g_since < 500) {
        return false;
    }
    const Sample sample = ReadSample();
    if (!sample.valid) {
        return false;
    }
    Assess(sample);
    return g_stage == 4 ? Finish() : false;
}

}  // namespace autotest
