#include "vehicle/vehicle_loader.h"

#include "core/log.h"
#include "core/module.h"
#include "game/dff_collision.h"
#include "game/game_api.h"
#include "game/rw_api.h"
#include "model/clump_builder.h"
#include "model/geometry_builder.h"
#include "model/gltf_document.h"
#include "texture/txd_builder.h"
#include "vehicle/hierarchy_plan.h"
#include "vehicle/vehicle_materials.h"
#include "vfs/content_index.h"

#include <set>
#include <string>
#include <vector>

namespace vehicle {
namespace {

std::set<int32_t> g_loadedFromAsset;

// eVehicleType VEHICLE_TYPE_AUTOMOBILE, the only class this stage builds.
constexpr int32_t kVehicleTypeAutomobile = 0;

void ReleaseGeometries(std::vector<model::AtomicSpec>& atomics) {
    for (const model::AtomicSpec& atomic : atomics) {
        game::RpGeometryDestroy(atomic.geometry);
    }
    atomics.clear();
}

bool BuildAtomic(const model::GltfDocument& document, const AtomicPlan& plan,
                 model::AtomicSpec& atomic, std::string& error) {
    model::MeshData mesh;
    for (const MeshSource& source : plan.sources) {
        if (!model::AppendMesh(document, source.node->mesh, source.bake, mesh, error)) {
            return false;
        }
    }
    std::vector<model::MaterialSpec> materials;
    bool matFx = false;
    for (const cgltf_material* material : mesh.materials) {
        model::MaterialSpec spec = model::DescribeMaterial(document, material);
        if (material) {
            ApplyVehicleConventions(document.Material(material), spec);
        }
        matFx = matFx || spec.envMap.present;
        materials.push_back(std::move(spec));
    }
    game::RpGeometry* geometry = model::CreateGeometry(mesh, materials, error);
    if (!geometry) {
        return false;
    }
    atomic = {plan.frame, geometry, matFx};
    return true;
}

// Runs while FindTextureCB is installed, so texture names resolve from
// vehicle.txd first and then from the model's own dictionary.
game::RpClump* BuildClump(const model::GltfDocument& document, const VehiclePlan& plan,
                          std::string& error) {
    std::vector<model::AtomicSpec> atomics;
    for (const AtomicPlan& atomicPlan : plan.atomics) {
        model::AtomicSpec atomic = {};
        if (!BuildAtomic(document, atomicPlan, atomic, error)) {
            ReleaseGeometries(atomics);
            return nullptr;
        }
        atomics.push_back(atomic);
    }
    return model::CreateClump(plan.frames, atomics);
}

// The model info of an asset this stage can load: a vehicle model of the
// automobile class on both the IDE and the manifest side. The TXD and the DFF
// are replaced together or not at all, since the DFF's texture names would
// not match a dictionary built from the glb.
void* SupportedModelInfo(const vfs::VehicleAsset& asset) {
    void* modelInfo = game::ModelInfo(asset.legacyId);
    if (!modelInfo || !game::IsVehicleModel(modelInfo)) {
        return nullptr;
    }
    if (game::VehicleType(modelInfo) != kVehicleTypeAutomobile ||
        asset.vehicleType != "automobile") {
        core::Log("%s: only automobiles are loaded in this stage", asset.modelName.c_str());
        return nullptr;
    }
    return modelInfo;
}

game::RpClump* ClumpFromAsset(const vfs::VehicleAsset& asset, std::string& error) {
    model::GltfDocument document;
    if (!document.Load(asset.glbPath, error)) {
        return nullptr;
    }
    VehiclePlan plan;
    if (!PlanAutomobile(document, asset.modelName, plan, error)) {
        return nullptr;
    }
    game::UseCommonVehicleTexDictionary();
    game::RpClump* clump = BuildClump(document, plan, error);
    game::StopUsingCommonVehicleTexDictionary();
    if (clump) {
        core::Log("%s: %u frames, %u atomics", asset.modelName.c_str(),
                  static_cast<unsigned>(plan.frames.size()),
                  static_cast<unsigned>(plan.atomics.size()));
    }
    return clump;
}

}  // namespace

bool LoadClump(game::RwStream* stream, int32_t modelId) {
    g_loadedFromAsset.erase(modelId);
    const vfs::VehicleAsset* asset = vfs::FindVehicle(modelId);
    void* modelInfo = asset ? SupportedModelInfo(*asset) : nullptr;
    if (!modelInfo) {
        return false;
    }
    game::StreamMark mark = {};
    if (!game::MarkStream(stream, mark)) {
        return false;
    }

    std::string error;
    game::RpClump* clump = ClumpFromAsset(*asset, error);
    if (!clump) {
        core::Log("%s: %s; loading the DFF instead", asset->modelName.c_str(), error.c_str());
        return false;
    }
    if (!game::ReadDffCollision(stream, modelInfo)) {
        core::Log("%s: no collision; loading the DFF instead", asset->modelName.c_str());
        game::RpClumpDestroy(clump);
        game::RewindStream(stream, mark);
        return false;
    }
    game::SetModelClump(modelInfo, clump);
    g_loadedFromAsset.insert(modelId);
    core::Log("%s: model %d loaded from %s", asset->modelName.c_str(), modelId,
              core::Narrow(asset->glbPath).c_str());
    return true;
}

bool LoadedFromAsset(int32_t modelId) {
    return g_loadedFromAsset.count(modelId) != 0;
}

game::RwTexDictionary* BuildTxd(int32_t txdIndex) {
    for (const vfs::VehicleAsset& asset : vfs::Vehicles()) {
        void* modelInfo = game::ModelInfo(asset.legacyId);
        if (!modelInfo || game::ModelTxdIndex(modelInfo) != txdIndex ||
            !SupportedModelInfo(asset)) {
            continue;
        }
        model::GltfDocument document;
        std::string error;
        if (!document.Load(asset.glbPath, error)) {
            core::Log("%s: %s; loading the TXD instead", asset.modelName.c_str(), error.c_str());
            return nullptr;
        }
        game::RwTexDictionary* dictionary = texture::BuildDictionary(document, asset.directory);
        core::Log("%s: texture dictionary %d built from the asset", asset.modelName.c_str(),
                  txdIndex);
        return dictionary;
    }
    return nullptr;
}

}  // namespace vehicle
