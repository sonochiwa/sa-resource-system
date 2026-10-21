#include "autotest/object_role_test.h"

#include "autotest/audit_state.h"
#include "autotest/save_start.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/debug_addresses.h"
#include "game/edited_clip_addresses.h"
#include "game/frontend.h"
#include "game/game_api.h"
#include "game/object_role_test_addresses.h"
#include "game/render_test_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_damage_addresses.h"
#include "registry/content_scan.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <utility>
#include <vector>

namespace autotest {
namespace {

using GameFunction = void(__cdecl*)();
using RenderFunction = void(__cdecl*)(void*);
GameFunction g_pads = nullptr;
GameFunction g_process = nullptr;
RenderFunction g_render = nullptr;
void* g_animated = nullptr;
void* g_timed = nullptr;
DWORD g_started = 0;
DWORD g_phaseStarted = 0;
DWORD g_sampled = 0;
unsigned g_phase = 0;
unsigned g_draws = 0;
unsigned g_samples = 0;
unsigned g_moved = 0;
unsigned g_timeAdvanced = 0;
float g_previousTime = 0;
bool g_measuring = false;
bool g_done = false;
std::vector<float> g_previousPose;
std::vector<game::RwFrame*> g_previousFrames;
constexpr int32_t kAnimatedModel = 13562;
constexpr int32_t kTimedModel = 19002;
constexpr std::array<uint8_t, 3> kHours = {0, 12, 23};
constexpr std::array<bool, 3> kVisible = {true, false, true};

template <typename T>
const T& Field(const void* object, size_t offset) {
    return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(object) + offset);
}

void Finish(const char* reason) {
    if (g_done) {
        return;
    }
    g_done = true;
    core::Log("object roles: %s samples %u moved %u time-advanced %u", reason,
              g_samples, g_moved, g_timeAdvanced);
    if (g_phaseStarted) {
        reinterpret_cast<void(__thiscall*)(void*)>(game::kDamageRestoreCamera.address)(
            reinterpret_cast<void*>(game::kTheCamera));
    }
    game::RequestQuit();
}

void* FindEntity(int32_t model) {
    using Find = void(__cdecl*)(uint32_t, const game::RwV3d&, float, bool, int16_t*,
                                int16_t, void**, bool, bool, bool, bool, bool);
    const game::RwV3d centre = {2496, -1672, 16};
    void* entities[8] = {};
    int16_t count = 0;
    reinterpret_cast<Find>(game::kRoleFindEntities.address)(
        model, centre, 25.0f, true, &count, 8, entities, true, false, false, false, false);
    return count == 1 ? entities[0] : nullptr;
}

void Camera() {
    const game::RwV3d source = {2505, -1683, 18};
    const game::RwV3d target = {2496, -1672, 17};
    const game::RwV3d up = {0, 0, 1};
    using Fixed = void(__thiscall*)(void*, const game::RwV3d&, const game::RwV3d&);
    using Control = void(__thiscall*)(void*, const game::RwV3d&, int32_t, int32_t);
    auto* camera = reinterpret_cast<void*>(game::kTheCamera);
    reinterpret_cast<Fixed>(game::kSetCamPositionForFixedMode.address)(camera, source, up);
    reinterpret_cast<Control>(game::kTakeControlNoEntity.address)(
        camera, target, game::kSwitchJumpCut, game::kCameraOwnerScript);
}

void StartPhase() {
    g_phaseStarted = GetTickCount();
    g_measuring = false;
    g_draws = 0;
    reinterpret_cast<void(__cdecl*)(uint8_t, uint8_t, uint8_t)>(
        game::kSetGameClock.address)(kHours[g_phase], 0, 1);
    core::Log("object roles: PHASE %u hour %u expected-visible %u", g_phase,
              kHours[g_phase], kVisible[g_phase] ? 1u : 0u);
}

bool StartScene() {
    g_animated = FindEntity(kAnimatedModel);
    g_timed = FindEntity(kTimedModel);
    if (!g_animated || !g_timed) {
        return false;
    }
    const auto* content = registry::ActiveContent();
    const auto* timed = content ? content->assets.FindByPath("objects/ownarea/rs_time_probe") :
                                  nullptr;
    const auto* animated = content ? content->assets.FindByPath("objects/countrye/bigsprunkpole") :
                                     nullptr;
    auto* info = game::ModelInfo(kTimedModel);
    if (!timed || !animated || timed->Id() != kTimedModel ||
        animated->Id() != kAnimatedModel || timed->type != registry::AssetType::kTimedObject ||
        animated->type != registry::AssetType::kAnimatedObject || !info || !BeginAuditState()) {
        Finish("FAILED native model or player missing");
        return false;
    }
    const auto* time = reinterpret_cast<const uint8_t*(__thiscall*)(void*)>(
        game::kRoleTimeInfo.address)(info);
    core::Log("object roles: native time window %u %u", time[0], time[1]);
    if (time[0] != 20 || time[1] != 6) {
        Finish("FAILED native time window");
        return false;
    }
    Camera();
    StartPhase();
    core::Log("object roles: READY native IPL models %d %d", kAnimatedModel, kTimedModel);
    return true;
}

bool ReadPose(game::RwFrame* root, std::vector<game::RwFrame*>& frames,
              std::vector<float>& pose) {
    std::vector<game::RwFrame*> pending;
    if (root && root->child) {
        pending.push_back(root->child);
    }
    while (!pending.empty() && frames.size() < 128) {
        auto* frame = pending.back();
        pending.pop_back();
        if (std::find(frames.begin(), frames.end(), frame) != frames.end()) {
            return false;
        }
        frames.push_back(frame);
        for (const auto& vector : {frame->modelling.right, frame->modelling.up,
                                  frame->modelling.at, frame->modelling.pos}) {
            for (const float value : {vector.x, vector.y, vector.z}) {
                if (!std::isfinite(value)) {
                    return false;
                }
                pose.push_back(value);
            }
        }
        if (frame->next) {
            pending.push_back(frame->next);
        }
        if (frame->child) {
            pending.push_back(frame->child);
        }
    }
    return pending.empty() && !frames.empty();
}

void SampleAnimation() {
    const auto* object = Field<const game::RwObject*>(g_animated, game::kEntityRwObject);
    if (!object || object->type != 2 || !object->parent) {
        Finish("FAILED animated native clump missing");
        return;
    }
    using Association = void*(__cdecl*)(const void*);
    const void* association = reinterpret_cast<Association>(
        game::kClumpFirstAssociation.address)(object);
    std::vector<game::RwFrame*> frames;
    std::vector<float> pose;
    if (!association || !ReadPose(static_cast<game::RwFrame*>(object->parent), frames, pose)) {
        Finish("FAILED native animation or finite child pose missing");
        return;
    }
    const float time = Field<float>(association, game::kEditedClipTime);
    const float blend = Field<float>(association, game::kAssociationBlendAmount);
    if (!std::isfinite(time) || !std::isfinite(blend) || blend < 0.99f) {
        Finish("FAILED native animation time or blend");
        return;
    }
    float delta = 0;
    if (g_samples) {
        if (frames != g_previousFrames || pose.size() != g_previousPose.size()) {
            Finish("FAILED animated child frame identity changed");
            return;
        }
        for (size_t i = 0; i < pose.size(); ++i) {
            delta = std::max(delta, std::fabs(pose[i] - g_previousPose[i]));
        }
        g_moved += delta > 0.0001f ? 1u : 0u;
        g_timeAdvanced += std::fabs(time - g_previousTime) > 0.001f ? 1u : 0u;
    }
    ++g_samples;
    core::Log("object roles: animation sample %u frames %zu time %.6f blend %.6f "
              "child-delta %.6f", g_samples, frames.size(), time, blend, delta);
    g_previousTime = time;
    g_previousPose = std::move(pose);
    g_previousFrames = std::move(frames);
}

void __cdecl RenderEntity(void* entity) {
    if (!g_done && g_measuring && entity == g_timed) {
        ++g_draws;
    }
    g_render(entity);
}

void AssessPhase() {
    const auto hours = *reinterpret_cast<const uint8_t*>(game::kRoleClockHours);
    const auto minutes = *reinterpret_cast<const uint8_t*>(game::kRoleClockMinutes);
    const bool pass = hours == kHours[g_phase] &&
                      (kVisible[g_phase] ? g_draws >= 30 : g_draws == 0);
    core::Log("object roles: phase %u %s clock %u:%u draws %u rw %p", g_phase,
              pass ? "PASS" : "FAILED", hours, minutes, g_draws,
              Field<void*>(g_timed, game::kEntityRwObject));
    if (!pass) {
        Finish("FAILED timed visibility");
    } else if (++g_phase < kHours.size()) {
        StartPhase();
    } else {
        Finish(g_samples >= 20 && g_moved >= 5 && g_timeAdvanced >= 10 ?
                   "PASSED" : "FAILED insufficient automatic animation motion");
    }
}

void __cdecl UpdatePads() {
    if (DriveSaveStart(g_pads)) {
        return;
    }
    if (!g_started) {
        game::SkipToNewGame();
    }
    g_pads();
}

void __cdecl GameProcess() {
    g_process();
    if (g_done || game::GameState() != 9 || !SaveStartReady()) {
        return;
    }
    const DWORD now = GetTickCount();
    if (!g_started) {
        g_started = now;
        game::RequestModel(kAnimatedModel, 0);
        game::RequestModel(kTimedModel, 0);
        game::LoadAllRequestedModels(false);
    }
    if (now - g_started > 90000) {
        Finish("FAILED scene timeout");
        return;
    }
    if (!g_phaseStarted) {
        StartScene();
        return;
    }
    if (!AuditPlayerValid()) {
        Finish("FAILED player state");
        return;
    }
    if (now - g_phaseStarted < 2000) {
        return;
    }
    g_measuring = true;
    if (now - g_sampled >= 1000) {
        g_sampled = now;
        SampleAnimation();
    }
    if (!g_done && now - g_phaseStarted >= 12000) {
        AssessPhase();
    }
}

}  // namespace

bool CreateObjectRoleTestHooks() {
    char value[4] = {};
    const DWORD length = GetEnvironmentVariableA("RESOURCESYSTEM_OBJECT_ROLE_TEST", value, 4);
    if (!length) {
        return false;
    }
    char seed[4] = {};
    if (length != 1 || value[0] != '1' ||
        GetEnvironmentVariableA("RESOURCESYSTEM_AUTOTEST_SEED_SLOT", seed, 4) != 1 ||
        seed[0] < '1' || seed[0] > '8') {
        core::Log("object roles: explicit flag 1 and seed slot 1-8 required");
        return false;
    }
    for (const auto* site : {&game::kRoleFindEntities, &game::kRoleTimeInfo,
             &game::kSetGameClock, &game::kSetCamPositionForFixedMode,
             &game::kTakeControlNoEntity, &game::kDamageRestoreCamera,
             &game::kClumpFirstAssociation}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    if (!PrepareSaveStart() || !PrepareAuditState() || !game::VerifyAutotestSites() ||
        !core::CreateHook(game::kUpdatePads, reinterpret_cast<void*>(&UpdatePads),
                          reinterpret_cast<void**>(&g_pads), true)) {
        return false;
    }
    if (!core::CreateHook(game::kGameProcess, reinterpret_cast<void*>(&GameProcess),
                          reinterpret_cast<void**>(&g_process))) {
        core::RemoveHook(game::kUpdatePads);
        return false;
    }
    if (!core::CreatePatternHook(game::kRoleRenderEntity, reinterpret_cast<void*>(&RenderEntity),
                                 reinterpret_cast<void**>(&g_render))) {
        core::RemoveHook(game::kGameProcess);
        core::RemoveHook(game::kUpdatePads);
        return false;
    }
    core::Log("object roles: installed; native IPL, clock and automatic animation observation");
    return true;
}

}  // namespace autotest
