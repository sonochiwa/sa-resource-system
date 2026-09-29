#include "autotest/model_test.h"

#include "autotest/object_dump.h"
#include "autotest/ped_dump.h"
#include "autotest/vehicle_dump.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "game/test_addresses.h"
#include "object/object_loader.h"
#include "ped/ped_loader.h"
#include "vehicle/vehicle_loader.h"

#include <windows.h>

#include <vector>

namespace autotest {
namespace {

using RequestNamedFunction = void(__cdecl*)(int32_t, const char*, int32_t);

void Request(int32_t modelId, const std::string& slotName) {
    if (slotName.empty()) {
        game::RequestModel(modelId, game::kStreamingGameRequired);
    } else if (core::VerifyPattern(game::kRequestNamedModel)) {
        reinterpret_cast<RequestNamedFunction>(game::kRequestNamedModel.address)(
            modelId, slotName.c_str(), game::kStreamingGameRequired);
    }
    game::LoadAllRequestedModels(false);
}

}  // namespace

void ReleaseModel(int32_t modelId) {
    void* modelInfo = game::ModelInfo(modelId);
    game::SetModelIsDeletable(modelId);
    if (!modelInfo || game::ModelRefCount(modelInfo) != 0) {
        return;
    }
    const int32_t txd = game::ModelTxdIndex(modelInfo);
    const std::vector<int32_t> remaps =
        game::IsVehicleModel(modelInfo) ? RemapTxdSlots(modelId) : std::vector<int32_t>();
    game::RemoveModel(modelId);
    for (const int32_t slot : remaps) {
        if (game::TxdDictionary(slot) && game::TxdRefCount(slot) == 0) {
            game::RemoveModel(game::kTxdStreamingBase + slot);
        }
    }
    if (game::TxdDictionary(txd) && game::TxdRefCount(txd) == 0) {
        game::RemoveModel(game::kTxdStreamingBase + txd);
    }
}

bool IsObjectModel(void* modelInfo) {
    const uint8_t type = game::ModelType(modelInfo);
    return type == game::kModelInfoTypeAtomic || type == game::kModelInfoTypeTime ||
           type == game::kModelInfoTypeWeapon || type == game::kModelInfoTypeClump;
}

void DumpModel(int32_t modelId) {
    void* modelInfo = game::ModelInfo(modelId);
    if (modelInfo && game::IsPedModel(modelInfo)) {
        DumpPedModel(modelId, ped::LoadedFromAsset(modelId) ? "glb" : "dff");
    } else if (modelInfo && game::IsVehicleModel(modelInfo)) {
        DumpVehicleModel(modelId, vehicle::LoadedFromAsset(modelId) ? "glb" : "dff");
    } else {
        DumpObjectModel(modelId, object::LoadedFromAsset(modelId) ? "glb" : "dff");
    }
}

void TestModel(int32_t modelId, const std::string& slotName) {
    static const bool objectSites = game::VerifyObjectSites();
    void* modelInfo = game::ModelInfo(modelId);
    const bool ped = modelInfo && game::IsPedModel(modelInfo);
    const bool vehicle = modelInfo && game::IsVehicleModel(modelInfo);
    if (!ped && !vehicle && !(modelInfo && objectSites && IsObjectModel(modelInfo))) {
        core::Log("autotest: model %d is no vehicle, ped, object or weapon; skipped", modelId);
        return;
    }
    const DWORD start = GetTickCount();
    Request(modelId, slotName);
    if (vehicle) {
        for (const int32_t slot : RemapTxdSlots(modelId)) {
            game::RequestModel(game::kTxdStreamingBase + slot, game::kStreamingGameRequired);
        }
        game::LoadAllRequestedModels(false);
    }
    DumpModel(modelId);
    if (modelId != game::kMaleModel) {
        ReleaseModel(modelId);
    }
    core::Log("autotest: model %d done in %lu ms", modelId, GetTickCount() - start);
}

}  // namespace autotest
