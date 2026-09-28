#include "ped/ped_loader.h"

#include "cook/cook_store.h"
#include "cook/cooked_file.h"
#include "core/byte_stream.h"
#include "core/log.h"
#include "core/module.h"
#include "game/game_api.h"
#include "game/rw_api.h"
#include "model/clump_record.h"
#include "model/record_clump.h"
#include "model/gltf_document.h"
#include "ped/ped_skeleton.h"
#include "ped/skin_stream.h"
#include "texture/txd_builder.h"
#include "vfs/content_index.h"

#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ped {
namespace {

std::set<int32_t> g_loadedFromAsset;

// One skinned atomic on the frame of its nearest joint, with the stock
// hierarchy's HAnim data on the frames.
bool PlanRecord(const model::GltfDocument& document, const std::string& modelName,
                model::ClumpRecord& record, std::string& error) {
    SkeletonPlan plan;
    if (!PlanSkeleton(document, modelName, plan, error)) {
        return false;
    }
    model::AtomicRecord atomic;
    model::MeshData& mesh = atomic.geometry.mesh;
    if (!model::AppendMesh(document, plan.meshNode->mesh, model::Identity(), mesh, error)) {
        return false;
    }
    model::WeldVertices(mesh);
    if (!SkinStream(mesh, plan.boneOfJoint, plan.inverseBinds, atomic.geometry.skin, error)) {
        return false;
    }
    for (const cgltf_material* material : mesh.materials) {
        atomic.geometry.materials.push_back(model::DescribeMaterial(document, material));
        atomic.matFx = atomic.matFx || atomic.geometry.materials.back().envMap.present;
    }
    model::StripGltfLinks(mesh);
    atomic.frame = plan.atomicFrame;
    atomic.skinned = true;
    record.frames = std::move(plan.frames);
    record.atomics.push_back(std::move(atomic));
    return true;
}

// The record of a model: from its cooked file when the stream holds one, else
// planned from the glb (its streamed copy, or the file).
bool ReadRecord(const vfs::PedAsset& asset, game::RwStream* stream, model::ClumpRecord& record,
                bool& cooked, std::string& error) {
    const uint8_t* data = nullptr;
    size_t size = 0;
    if (!game::MemoryStreamBytes(stream, data, size)) {
        data = nullptr;
        size = 0;
    }
    cook::CookedView view;
    if (cook::ReadCooked(data, size, view) && view.kind == cook::Kind::kClump) {
        core::ByteReader reader(view.payload, view.payloadSize);
        if (model::ReadClumpRecord(reader, record)) {
            cooked = true;
            return true;
        }
    }
    record = {};
    model::GltfDocument document;
    const model::GlbView glb =
        cook::IsCooked(data, size) ? model::GlbView{} : model::GlbInBuffer(data, size);
    return document.Load(asset.glbPath, error, glb) &&
           PlanRecord(document, asset.modelName, record, error);
}

}  // namespace

bool LoadClump(game::RwStream* stream, int32_t modelId) {
    g_loadedFromAsset.erase(modelId);
    const vfs::PedAsset* asset = vfs::FindPed(modelId);
    void* modelInfo = asset ? game::ModelInfo(modelId) : nullptr;
    if (!modelInfo) {
        return false;
    }
    if (!game::IsPedModel(modelInfo)) {
        core::Log("%s: model %d is not a ped", asset->modelName.c_str(), modelId);
        return false;
    }
    model::ClumpRecord record;
    bool cooked = false;
    std::string error;
    // Material textures resolve in the ped's own dictionary, which the
    // streaming code makes current before it reads the model.
    game::RpClump* clump = ReadRecord(*asset, stream, record, cooked, error)
                               ? model::CreateClumpFromRecord(record, error)
                               : nullptr;
    if (!clump) {
        core::Log("%s: %s", asset->modelName.c_str(), error.c_str());
        return false;
    }
    if (!cooked) {
        std::vector<uint8_t> bytes;
        core::ByteWriter writer(bytes);
        model::WriteClumpRecord(record, writer);
        cook::SaveTarget(modelId, cook::WriteCooked(cook::Kind::kClump, {}, bytes));
    }
    game::SetModelClump(modelInfo, clump);
    g_loadedFromAsset.insert(modelId);
    core::Log("%s: model %d loaded from %s", asset->modelName.c_str(), modelId,
              core::Narrow(asset->glbPath).c_str());
    return true;
}

bool LoadPedClump(const std::wstring& glbPath, const std::string& modelName, int32_t modelId,
                  std::string& error) {
    g_loadedFromAsset.erase(modelId);
    void* modelInfo = game::ModelInfo(modelId);
    model::GltfDocument document;
    model::ClumpRecord record;
    game::RpClump* clump = modelInfo && document.Load(glbPath, error) &&
                                   PlanRecord(document, modelName, record, error)
                               ? model::CreateClumpFromRecord(record, error)
                               : nullptr;
    if (!clump) {
        return false;
    }
    game::SetModelClump(modelInfo, clump);
    g_loadedFromAsset.insert(modelId);
    core::Log("%s: model %d loaded from %s", modelName.c_str(), modelId,
              core::Narrow(glbPath).c_str());
    return true;
}

std::vector<uint8_t> BuildTxd(int32_t txdIndex, const model::GlbView& glb) {
    for (const vfs::PedAsset& asset : vfs::Peds()) {
        void* modelInfo = game::ModelInfo(asset.legacyId);
        if (!modelInfo || !game::IsPedModel(modelInfo) ||
            game::ModelTxdIndex(modelInfo) != txdIndex) {
            continue;
        }
        model::GltfDocument document;
        std::string error;
        if (!document.Load(asset.glbPath, error, glb)) {
            core::Log("%s: %s", asset.modelName.c_str(), error.c_str());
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

std::vector<uint8_t> CookModel(int32_t modelId) {
    const vfs::PedAsset* asset = vfs::FindPed(modelId);
    void* modelInfo = asset ? game::ModelInfo(modelId) : nullptr;
    if (!modelInfo || !game::IsPedModel(modelInfo)) {
        return {};
    }
    model::GltfDocument document;
    model::ClumpRecord record;
    std::string error;
    if (!document.Load(asset->glbPath, error) ||
        !PlanRecord(document, asset->modelName, record, error)) {
        return {};
    }
    std::vector<uint8_t> bytes;
    core::ByteWriter writer(bytes);
    model::WriteClumpRecord(record, writer);
    return cook::WriteCooked(cook::Kind::kClump, {}, bytes);
}

std::vector<uint8_t> CookDictionary(int32_t txdIndex) {
    const std::vector<uint8_t> file = BuildTxd(txdIndex, {});
    return file.empty() ? file : cook::WriteCooked(cook::Kind::kTextureDictionary, {}, file);
}

}  // namespace ped
