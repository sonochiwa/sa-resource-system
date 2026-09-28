#include "object/object_loader.h"

#include "core/log.h"
#include "core/module.h"
#include "cutscene/clump_loader.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "game/rw_api.h"
#include "model/clump_builder.h"
#include "object/object_breakable.h"
#include "object/object_effects.h"
#include "object/object_geometry.h"
#include "object/object_tree.h"
#include "registry/content_scan.h"

#include <cstddef>
#include <set>
#include <string>
#include <vector>

namespace object {
namespace {

// Frame names of the temporary clump an atomic model is read into; the
// "_dam" suffix makes SetRelatedModelInfoCB store the damaged atomic.
constexpr const char* kAtomicFrame = "atomic";
constexpr const char* kDamagedFrame = "atomic_dam";

std::set<int32_t> g_loadedFromAsset;

std::vector<game::RpAtomic*> ClumpAtomics(game::RpClump* clump) {
    std::vector<game::RpAtomic*> atomics;
    const game::RwLLLink* end = &clump->atomicList.link;
    for (game::RwLLLink* link = end->next; link != end; link = link->next) {
        atomics.push_back(reinterpret_cast<game::RpAtomic*>(
            reinterpret_cast<uint8_t*>(link) - offsetof(game::RpAtomic, inClumpLink)));
    }
    return atomics;
}

// Pipeline Set plugin data goes in before the model info sees the atomic.
void SetPipelines(game::RpClump* clump, const std::vector<GeometryResult>& results) {
    for (game::RpAtomic* atomic : ClumpAtomics(clump)) {
        for (const GeometryResult& result : results) {
            if (atomic->geometry == result.geometry && result.pipeline != 0) {
                game::ReadPipelinePlugin(atomic, &result.pipeline, sizeof(result.pipeline));
            }
        }
    }
}

std::vector<uint8_t> BreakableOf(const model::GltfDocument& document, const ObjectTree& tree,
                                 int owner, const std::string& modelName) {
    for (const DataNode& breakable : tree.breakables) {
        if (breakable.owner != owner) {
            continue;
        }
        std::string error;
        std::vector<uint8_t> stream = BuildBreakableStream(document, breakable, error);
        if (stream.empty()) {
            core::Log("%s: breakable data dropped: %s", modelName.c_str(), error.c_str());
        }
        return stream;
    }
    return {};
}

void Release(std::vector<GeometryResult>& results) {
    for (const GeometryResult& result : results) {
        game::RpGeometryDestroy(result.geometry);
    }
    results.clear();
}

bool BuildAtomics(const registry::Asset& asset, void* modelInfo,
                  const model::GltfDocument& document, const ObjectTree& tree,
                  std::vector<GeometryResult>& results, std::string& error) {
    std::vector<MeshNode> meshes[2];
    for (const MeshNode& mesh : tree.meshes) {
        meshes[mesh.owner == 1 ? 1 : 0].push_back(mesh);
    }
    if (meshes[0].empty()) {
        error = "no mesh without state";
        return false;
    }
    const bool damageable = game::IsDamageAtomicModel(modelInfo);
    if (!meshes[1].empty() && !damageable) {
        core::Log("%s: damaged mesh ignored; the IDE line lacks the damageable flag",
                  asset.modelName.c_str());
    }
    const std::vector<uint8_t> effects = BuildEffectStream(tree.effects);
    const std::vector<uint8_t> none;
    for (int owner = 0; owner < (damageable && !meshes[1].empty() ? 2 : 1); ++owner) {
        GeometryResult result;
        if (!BuildObjectGeometry(document, meshes[owner], model::Identity(),
                                 owner == 0 ? effects : none,
                                 BreakableOf(document, tree, owner, asset.modelName), result,
                                 error)) {
            Release(results);
            return false;
        }
        results.push_back(result);
    }
    return true;
}

bool BuildClumpParts(const model::GltfDocument& document, const ObjectTree& tree,
                     const std::string& modelName, std::vector<model::FrameSpec>& frames,
                     std::vector<model::AtomicSpec>& atomics, std::vector<GeometryResult>& results,
                     std::string& error) {
    std::vector<model::Mat4> rigid;
    for (const FrameNode& frame : tree.frames) {
        rigid.push_back(frame.parent < 0 ? model::Identity() : model::RigidPart(frame.world));
        const model::Mat4 local =
            frame.parent < 0 ? model::Identity()
                             : model::Multiply(model::InverseAffine(
                                                   rigid[static_cast<size_t>(frame.parent)]),
                                               rigid.back());
        frames.push_back({frame.name, frame.parent, local});
    }
    std::vector<uint8_t> effects = BuildEffectStream(tree.effects);
    const std::vector<uint8_t> none;
    for (const MeshNode& mesh : tree.meshes) {
        GeometryResult result;
        const model::Mat4 space = model::InverseAffine(rigid[static_cast<size_t>(mesh.owner)]);
        if (!BuildObjectGeometry(document, {mesh}, space, effects, none, result, error)) {
            Release(results);
            return false;
        }
        effects.clear();
        results.push_back(result);
        atomics.push_back({mesh.owner, result.geometry, result.matFx});
    }
    if (!effects.empty()) {
        core::Log("%s: 2dfx dropped; the model has no atomic to carry them", modelName.c_str());
    }
    return true;
}

// The glb the streaming code read into the stream, if it holds one.
model::GlbView StreamedGlb(game::RwStream* stream) {
    const uint8_t* data = nullptr;
    size_t size = 0;
    return game::MemoryStreamBytes(stream, data, size) ? model::GlbInBuffer(data, size)
                                                         : model::GlbView{};
}

}  // namespace

const registry::Asset* ServedObject(int32_t modelId) {
    const registry::Asset* asset = registry::ServedAsset(modelId);
    if (!asset || asset->glbPath.empty()) {
        return nullptr;
    }
    switch (asset->type) {
    case registry::AssetType::kObject:
    case registry::AssetType::kTimedObject:
    case registry::AssetType::kAnimatedObject:
    case registry::AssetType::kClump:
    case registry::AssetType::kWeapon:
        return asset;
    default:
        return nullptr;
    }
}

bool LoadAtomicModel(int32_t modelId, game::RwStream* stream) {
    g_loadedFromAsset.erase(modelId);
    const registry::Asset* asset = ServedObject(modelId);
    void* modelInfo = game::ModelInfo(modelId);
    if (!asset || !modelInfo || (asset->type != registry::AssetType::kObject &&
                                     asset->type != registry::AssetType::kTimedObject)) {
        return false;
    }
    const uint8_t type = game::ModelType(modelInfo);
    if (type != game::kModelInfoTypeAtomic && type != game::kModelInfoTypeTime) {
        core::Log("%s: model %d is not an atomic model", asset->modelName.c_str(), modelId);
        return false;
    }
    model::GltfDocument document;
    ObjectTree tree;
    std::vector<GeometryResult> results;
    std::string error;
    // Upgrade parts find their textures in vehicle.txd before their own
    // dictionary, as CFileLoader::LoadAtomicFile reads them.
    const bool vehicleTxdFirst = game::UsesCommonVehicleTxd(modelInfo);
    if (vehicleTxdFirst) {
        game::UseCommonVehicleTexDictionary();
    }
    const bool built =
        document.Load(asset->glbPath, error, StreamedGlb(stream)) &&
        BuildObjectTree(document, ModelKind::kAtomic, asset->modelName, tree, error) &&
        BuildAtomics(*asset, modelInfo, document, tree, results, error);
    if (vehicleTxdFirst) {
        game::StopUsingCommonVehicleTexDictionary();
    }
    if (!built) {
        core::Log("%s: %s", asset->modelName.c_str(), error.c_str());
        return false;
    }
    std::vector<model::FrameSpec> frames = {{kAtomicFrame, -1, model::Identity()}};
    std::vector<model::AtomicSpec> atomics = {{0, results[0].geometry, results[0].matFx}};
    if (results.size() > 1) {
        frames.push_back({kDamagedFrame, 0, model::Identity()});
        atomics.push_back({1, results[1].geometry, results[1].matFx});
    }
    game::RpClump* clump = model::CreateClump(frames, atomics);
    if (!clump) {
        core::Log("%s: clump creation failed", asset->modelName.c_str());
        return false;
    }
    SetPipelines(clump, results);
    for (game::RpAtomic* atomic : ClumpAtomics(clump)) {
        game::SetRelatedModelInfo(modelId, atomic, clump);
    }
    game::RpClumpDestroy(clump);
    g_loadedFromAsset.insert(modelId);
    core::Log("%s: model %d loaded from %s", asset->modelName.c_str(), modelId,
              core::Narrow(asset->glbPath).c_str());
    return true;
}

bool LoadClumpModel(int32_t modelId, game::RwStream* stream) {
    g_loadedFromAsset.erase(modelId);
    const registry::Asset* asset = ServedObject(modelId);
    void* modelInfo = game::ModelInfo(modelId);
    if (!asset || !modelInfo) {
        return false;
    }
    const bool weapon = asset->type == registry::AssetType::kWeapon;
    if (!weapon && asset->type != registry::AssetType::kAnimatedObject &&
        asset->type != registry::AssetType::kClump) {
        return false;
    }
    const uint8_t type = game::ModelType(modelInfo);
    if (type != (weapon ? game::kModelInfoTypeWeapon : game::kModelInfoTypeClump)) {
        core::Log("%s: model %d is not a %s model", asset->modelName.c_str(), modelId,
                  weapon ? "weapon" : "clump");
        return false;
    }
    model::GltfDocument document;
    ObjectTree tree;
    std::vector<model::FrameSpec> frames;
    std::vector<model::AtomicSpec> atomics;
    std::vector<GeometryResult> results;
    std::string error;
    if (!document.Load(asset->glbPath, error, StreamedGlb(stream))) {
        core::Log("%s: %s", asset->modelName.c_str(), error.c_str());
        return false;
    }
    // A skinned clump (the hands of the cutscenes, the parachute) is laid
    // out as a clump loaded by name is, HAnim hierarchy and skin included.
    if (!weapon && document.data().skins_count > 0) {
        game::RpClump* clump = cutscene::BuildNamedClump(document, error);
        if (!clump) {
            core::Log("%s: %s", asset->modelName.c_str(), error.c_str());
            return false;
        }
        game::SetModelClump(modelInfo, clump);
        g_loadedFromAsset.insert(modelId);
        core::Log("%s: model %d loaded from %s (skinned clump)", asset->modelName.c_str(),
                  modelId, core::Narrow(asset->glbPath).c_str());
        return true;
    }
    if (!BuildObjectTree(document, weapon ? ModelKind::kWeapon : ModelKind::kClump,
                         asset->modelName, tree, error) ||
        !BuildClumpParts(document, tree, asset->modelName, frames, atomics, results, error)) {
        core::Log("%s: %s", asset->modelName.c_str(), error.c_str());
        return false;
    }
    game::RpClump* clump = model::CreateClump(frames, atomics);
    if (!clump) {
        core::Log("%s: clump creation failed", asset->modelName.c_str());
        return false;
    }
    SetPipelines(clump, results);
    game::SetModelClump(modelInfo, clump);
    g_loadedFromAsset.insert(modelId);
    core::Log("%s: model %d loaded from %s (%u frames, %u atomics)", asset->modelName.c_str(),
              modelId, core::Narrow(asset->glbPath).c_str(),
              static_cast<unsigned>(frames.size()), static_cast<unsigned>(atomics.size()));
    return true;
}

bool LoadedFromAsset(int32_t modelId) {
    return g_loadedFromAsset.count(modelId) != 0;
}

}  // namespace object
