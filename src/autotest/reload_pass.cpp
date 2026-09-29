#include "autotest/reload_pass.h"

#include "autotest/model_test.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/test_addresses.h"

#include <set>

namespace autotest {
namespace {

// Game frames the world gets to recreate and render the instances of a
// reloaded model; buildings take their night colours into the prelight when
// they render (CCustomBuildingDNPipeline::PreRenderUpdate).
constexpr int32_t kResidentFrames = 60;

using GameFunction = void(__cdecl*)();

std::vector<int32_t> g_waiting;
int32_t g_framesLeft = 0;

}  // namespace

void StartReloadPass(const std::vector<int32_t>& models,
                     const std::map<int32_t, std::string>& slotNames) {
    core::Log("autotest: reload pass");
    std::set<int32_t> resident;
    for (const int32_t modelId : models) {
        void* modelInfo = game::ModelInfo(modelId);
        if (modelInfo && game::ModelClump(modelInfo) && game::ModelRefCount(modelInfo) != 0) {
            resident.insert(modelId);
        }
    }
    if (!resident.empty() && core::VerifyPattern(game::kDeleteAllRwObjects)) {
        reinterpret_cast<GameFunction>(game::kDeleteAllRwObjects.address)();
    }
    for (const int32_t modelId : models) {
        void* modelInfo = game::ModelInfo(modelId);
        if (!modelInfo) {
            continue;
        }
        ReleaseModel(modelId);
        if (game::ModelClump(modelInfo)) {
            core::Log("autotest: model %d stays referenced (%u references); not reloaded",
                      modelId, game::ModelRefCount(modelInfo));
        }
    }
    core::Log("autotest: %u models the world used, reloaded after %d frames",
              static_cast<unsigned>(resident.size()), kResidentFrames);
    for (const int32_t modelId : models) {
        void* modelInfo = game::ModelInfo(modelId);
        if (!modelInfo || game::ModelClump(modelInfo)) {
            continue;
        }
        if (resident.count(modelId) != 0) {
            game::RequestModel(modelId, game::kStreamingGameRequired);
            g_waiting.push_back(modelId);
            continue;
        }
        const auto slot = slotNames.find(modelId);
        TestModel(modelId, slot == slotNames.end() ? std::string() : slot->second);
    }
    game::LoadAllRequestedModels(false);
    g_framesLeft = kResidentFrames;
}

bool RunReloadPassFrame() {
    if (g_waiting.empty() || --g_framesLeft > 0) {
        return g_waiting.empty();
    }
    for (const int32_t modelId : g_waiting) {
        DumpModel(modelId);
        game::SetModelIsDeletable(modelId);
    }
    core::Log("autotest: %u world models dumped after reloading",
              static_cast<unsigned>(g_waiting.size()));
    g_waiting.clear();
    return true;
}

}  // namespace autotest
