#include "ped/ped_loader.h"

#include "core/byte_stream.h"
#include "core/log.h"
#include "core/module.h"
#include "game/game_api.h"
#include "game/rw_api.h"
#include "model/clump_record.h"
#include "model/gltf_document.h"
#include "model/record_clump.h"
#include "native/native_file.h"
#include "native/native_store.h"
#include "object/object_txd.h"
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

}  // namespace

// One skinned atomic on the frame of its nearest joint, with the stock
// hierarchy's HAnim data on the frames.
bool PlanPedRecord(const model::GltfDocument& document, const std::string& modelName,
                   model::ClumpRecord& record, std::string& error) {
    SkeletonPlan plan;
    if (!PlanSkeleton(document, modelName, plan, error)) {
        return false;
    }
    model::LogRigid(modelName, plan.rigid);
    model::AtomicRecord atomic;
    model::MeshData& mesh = atomic.geometry.mesh;
    if (!model::AppendMesh(document, plan.meshNode->mesh, model::Identity(), mesh, error)) {
        return false;
    }
    if (!SkinStream(mesh, plan.boneOfJoint, plan.inverseBinds, plan.inverseBindWords,
                    atomic.geometry.skin, error)) {
        return false;
    }
    for (const cgltf_material* material : mesh.materials) {
        atomic.geometry.materials.push_back(model::DescribeMaterial(document, material));
        atomic.matFx = atomic.matFx || model::NeedsMatFx(atomic.geometry.materials.back());
    }
    model::StripGltfLinks(mesh);
    atomic.frame = plan.atomicFrame;
    atomic.skinned = true;
    record.frames = std::move(plan.frames);
    record.atomics.push_back(std::move(atomic));
    return true;
}

namespace {

// The record of a model: from its native file when the stream holds one, else
// planned from the glb (its streamed copy, or the file).
bool ReadRecord(const vfs::PedAsset& asset, game::RwStream* stream, model::ClumpRecord& record,
                bool& fromNative, std::string& error) {
    const uint8_t* data = nullptr;
    size_t size = 0;
    if (!game::MemoryStreamBytes(stream, data, size)) {
        data = nullptr;
        size = 0;
    }
    native::FileView view;
    if (native::ReadNativeFile(data, size, view) && view.kind == native::Kind::kClump) {
        core::ByteReader reader(view.payload, view.payloadSize);
        if (model::ReadClumpRecord(reader, record)) {
            fromNative = true;
            return true;
        }
    }
    record = {};
    model::GltfDocument document;
    const model::GlbView glb =
        native::IsNativeFile(data, size) ? model::GlbView{} : model::GlbInBuffer(data, size);
    return document.Load(asset.glbPath, error, glb) &&
           PlanPedRecord(document, asset.modelName, record, error);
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
    bool fromNative = false;
    std::string error;
    // Material textures resolve in the ped's own dictionary, which the
    // streaming code makes current before it reads the model.
    game::RpClump* clump = ReadRecord(*asset, stream, record, fromNative, error)
                               ? model::CreateClumpFromRecord(record, error)
                               : nullptr;
    if (!clump) {
        core::Log("%s: %s", asset->modelName.c_str(), error.c_str());
        return false;
    }
    if (!fromNative) {
        std::vector<uint8_t> bytes;
        core::ByteWriter writer(bytes);
        model::WriteClumpRecord(record, writer);
        native::SaveTarget(modelId, native::WriteNativeFile(native::Kind::kClump, {}, bytes));
    }
    game::SetModelClump(modelInfo, clump);
    g_loadedFromAsset.insert(modelId);
    core::Log("%s: model %d loaded from %s", asset->modelName.c_str(), modelId,
              core::Narrow(asset->glbPath).c_str());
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
        const object::DictionaryMembers members =
            object::LoadDictionaryMembers(txdIndex, source.providedElsewhere);
        core::Log("%s: texture dictionary %d built from the asset and %u objects",
                  asset.modelName.c_str(), txdIndex,
                  static_cast<unsigned>(members.parts.size()));
        return texture::BuildOwnedDictionary(document, source, members.parts);
    }
    return {};
}

bool LoadedFromAsset(int32_t modelId) {
    return g_loadedFromAsset.count(modelId) != 0;
}

std::vector<uint8_t> BuildNativeModel(int32_t modelId) {
    const vfs::PedAsset* asset = vfs::FindPed(modelId);
    void* modelInfo = asset ? game::ModelInfo(modelId) : nullptr;
    if (!modelInfo || !game::IsPedModel(modelInfo)) {
        return {};
    }
    model::GltfDocument document;
    model::ClumpRecord record;
    std::string error;
    if (!document.Load(asset->glbPath, error) ||
        !PlanPedRecord(document, asset->modelName, record, error)) {
        return {};
    }
    std::vector<uint8_t> bytes;
    core::ByteWriter writer(bytes);
    model::WriteClumpRecord(record, writer);
    return native::WriteNativeFile(native::Kind::kClump, {}, bytes);
}

std::vector<uint8_t> BuildNativeDictionary(int32_t txdIndex) {
    const std::vector<uint8_t> file = BuildTxd(txdIndex, {});
    return file.empty() ? file
                        : native::WriteNativeFile(native::Kind::kTextureDictionary, {}, file);
}

}  // namespace ped
