#include "ped/ped_loader.h"

#include "core/log.h"
#include "core/module.h"
#include "game/game_api.h"
#include "game/rw_api.h"
#include "model/clump_builder.h"
#include "model/geometry_builder.h"
#include "model/gltf_document.h"
#include "ped/ped_skeleton.h"
#include "ped/skin_stream.h"
#include "texture/txd_builder.h"
#include "vfs/content_index.h"

#include <set>
#include <string>
#include <vector>

namespace ped {
namespace {

std::set<int32_t> g_loadedFromAsset;

// Material textures resolve in the ped's own dictionary, which the streaming
// code makes current before it reads the model.
game::RpGeometry* BuildGeometry(const model::GltfDocument& document, const SkeletonPlan& plan,
                                bool& matFx, std::string& error) {
    model::MeshData mesh;
    if (!model::AppendMesh(document, plan.meshNode->mesh, model::Identity(), mesh, error)) {
        return nullptr;
    }
    model::WeldVertices(mesh);
    std::vector<uint8_t> skin;
    if (!SkinStream(mesh, plan.boneOfJoint, plan.inverseBinds, skin, error)) {
        return nullptr;
    }
    std::vector<model::MaterialSpec> materials;
    matFx = false;
    for (const cgltf_material* material : mesh.materials) {
        materials.push_back(model::DescribeMaterial(document, material));
        matFx = matFx || materials.back().envMap.present;
    }
    game::RpGeometry* geometry = model::CreateGeometry(mesh, materials, error);
    if (geometry) {
        game::ReadSkinPlugin(geometry, skin.data(), static_cast<uint32_t>(skin.size()));
    }
    return geometry;
}

game::RpClump* BuildClump(const model::GltfDocument& document, const std::string& modelName,
                          std::string& error) {
    SkeletonPlan plan;
    if (!PlanSkeleton(document, modelName, plan, error)) {
        return nullptr;
    }
    bool matFx = false;
    game::RpGeometry* geometry = BuildGeometry(document, plan, matFx, error);
    if (!geometry) {
        return nullptr;
    }
    if (!game::RpSkinGeometryGetSkin(geometry)) {
        game::RpGeometryDestroy(geometry);
        error = "the skin plugin rejected the skin data";
        return nullptr;
    }
    model::AtomicSpec atomic = {plan.atomicFrame, geometry, matFx};
    atomic.skinned = true;
    return model::CreateClump(plan.frames, {atomic});
}

}  // namespace

bool LoadClump(game::RwStream* stream, int32_t modelId) {
    g_loadedFromAsset.erase(modelId);
    const vfs::PedAsset* asset = vfs::FindPed(modelId);
    void* modelInfo = asset ? game::ModelInfo(modelId) : nullptr;
    if (!modelInfo || !stream) {
        return false;
    }
    if (!game::IsPedModel(modelInfo)) {
        core::Log("%s: model %d is not a ped; loading the DFF instead", asset->modelName.c_str(),
                  modelId);
        return false;
    }
    std::string error;
    if (!LoadPedClump(asset->glbPath, asset->modelName, modelId, error)) {
        core::Log("%s: %s; loading the DFF instead", asset->modelName.c_str(), error.c_str());
        return false;
    }
    return true;
}

bool LoadPedClump(const std::wstring& glbPath, const std::string& modelName, int32_t modelId,
                  std::string& error) {
    g_loadedFromAsset.erase(modelId);
    void* modelInfo = game::ModelInfo(modelId);
    model::GltfDocument document;
    game::RpClump* clump = nullptr;
    if (modelInfo && document.Load(glbPath, error)) {
        clump = BuildClump(document, modelName, error);
    }
    if (!clump) {
        return false;
    }
    game::SetModelClump(modelInfo, clump);
    g_loadedFromAsset.insert(modelId);
    core::Log("%s: model %d loaded from %s", modelName.c_str(), modelId,
              core::Narrow(glbPath).c_str());
    return true;
}

std::vector<uint8_t> BuildTxd(int32_t txdIndex) {
    for (const vfs::PedAsset& asset : vfs::Peds()) {
        void* modelInfo = game::ModelInfo(asset.legacyId);
        if (!modelInfo || !game::IsPedModel(modelInfo) ||
            game::ModelTxdIndex(modelInfo) != txdIndex) {
            continue;
        }
        model::GltfDocument document;
        std::string error;
        if (!document.Load(asset.glbPath, error)) {
            core::Log("%s: %s; loading the TXD instead", asset.modelName.c_str(), error.c_str());
            return {};
        }
        texture::DictionarySource source;
        source.glbDirectory = asset.directory;
        source.contentRoot = vfs::ContentRoot();
        source.providedElsewhere = [](const std::string&) { return false; };
        core::Log("%s: texture dictionary %d built from the asset", asset.modelName.c_str(),
                  txdIndex);
        return texture::BuildDictionary(document, source);
    }
    return {};
}

bool LoadedFromAsset(int32_t modelId) {
    return g_loadedFromAsset.count(modelId) != 0;
}

}  // namespace ped
