#include "object/object_loader.h"

#include "cook/cook_store.h"
#include "cook/cooked_file.h"
#include "core/byte_stream.h"
#include "core/log.h"
#include "core/module.h"
#include "cutscene/clump_loader.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "game/rw_api.h"
#include "model/clump_record.h"
#include "model/gltf_document.h"
#include "model/record_clump.h"
#include "object/object_breakable.h"
#include "object/object_effects.h"
#include "object/object_geometry.h"
#include "object/object_tree.h"
#include "registry/content_scan.h"

#include <cstddef>
#include <cstring>
#include <set>
#include <string>
#include <utility>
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

// The model's atomic on frame 0 and, for damageable models, the damaged
// atomic on a child frame.
bool PlanAtomics(const registry::Asset& asset, bool damageable,
                 const model::GltfDocument& document, const ObjectTree& tree,
                 model::ClumpRecord& record, std::string& error) {
    std::vector<MeshNode> meshes[2];
    for (const MeshNode& mesh : tree.meshes) {
        meshes[mesh.owner == 1 ? 1 : 0].push_back(mesh);
    }
    if (meshes[0].empty()) {
        error = "no mesh without state";
        return false;
    }
    if (!meshes[1].empty() && !damageable) {
        core::Log("%s: damaged mesh ignored; the IDE line lacks the damageable flag",
                  asset.modelName.c_str());
    }
    record.frames = {{kAtomicFrame, -1, model::Identity()}};
    const int owners = damageable && !meshes[1].empty() ? 2 : 1;
    for (int owner = 0; owner < owners; ++owner) {
        model::AtomicRecord atomic;
        atomic.frame = owner;
        if (!PlanObjectGeometry(document, meshes[owner], model::Identity(),
                                owner == 0 ? BuildEffectStream(tree.effects)
                                           : std::vector<uint8_t>(),
                                BreakableOf(document, tree, owner, asset.modelName), atomic,
                                error)) {
            return false;
        }
        record.atomics.push_back(std::move(atomic));
    }
    if (owners > 1) {
        record.frames.push_back({kDamagedFrame, 0, model::Identity()});
    }
    return true;
}

bool PlanClumpParts(const model::GltfDocument& document, const ObjectTree& tree,
                    const std::string& modelName, model::ClumpRecord& record,
                    std::string& error) {
    std::vector<model::Mat4> rigid;
    for (const FrameNode& frame : tree.frames) {
        rigid.push_back(frame.parent < 0 ? model::Identity() : model::RigidPart(frame.world));
        const model::Mat4 local =
            frame.parent < 0 ? model::Identity()
                             : model::Multiply(model::InverseAffine(
                                                   rigid[static_cast<size_t>(frame.parent)]),
                                               rigid.back());
        record.frames.push_back({frame.name, frame.parent, local});
    }
    std::vector<uint8_t> effects = BuildEffectStream(tree.effects);
    for (const MeshNode& mesh : tree.meshes) {
        model::AtomicRecord atomic;
        atomic.frame = mesh.owner;
        const model::Mat4 space = model::InverseAffine(rigid[static_cast<size_t>(mesh.owner)]);
        if (!PlanObjectGeometry(document, {mesh}, space, std::move(effects), {}, atomic, error)) {
            return false;
        }
        effects.clear();
        record.atomics.push_back(std::move(atomic));
    }
    if (!effects.empty()) {
        core::Log("%s: 2dfx dropped; the model has no atomic to carry them", modelName.c_str());
    }
    return true;
}

// objs and tobj models, upgrade parts included, are single atomics.
bool IsAtomicAsset(const registry::Asset& asset) {
    return asset.type == registry::AssetType::kObject ||
           asset.type == registry::AssetType::kTimedObject ||
           asset.type == registry::AssetType::kUpgrade;
}

// The layout the asset calls for, when the model info is of the matching
// type: objs and tobj models are atomics, anim and hier models clumps.
bool KindOf(const registry::Asset& asset, void* modelInfo, ModelKind& kind) {
    const uint8_t type = game::ModelType(modelInfo);
    switch (asset.type) {
    case registry::AssetType::kObject:
    case registry::AssetType::kTimedObject:
    case registry::AssetType::kUpgrade:
        kind = ModelKind::kAtomic;
        return type == game::kModelInfoTypeAtomic || type == game::kModelInfoTypeTime;
    case registry::AssetType::kAnimatedObject:
    case registry::AssetType::kClump:
        kind = ModelKind::kClump;
        return type == game::kModelInfoTypeClump;
    case registry::AssetType::kWeapon:
        kind = ModelKind::kWeapon;
        return type == game::kModelInfoTypeWeapon;
    default:
        return false;
    }
}

// What the record was planned for besides the asset's files: the model info
// type and the damageable flag, which the IDE line decides.
std::vector<uint8_t> CheckOf(void* modelInfo) {
    return {game::ModelType(modelInfo),
            static_cast<uint8_t>(game::IsDamageAtomicModel(modelInfo) ? 1 : 0)};
}

bool PlanRecord(const registry::Asset& asset, ModelKind kind, bool damageable,
                const model::GlbView& glb, model::ClumpRecord& record, std::string& error) {
    model::GltfDocument document;
    ObjectTree tree;
    if (!document.Load(asset.glbPath, error, glb)) {
        return false;
    }
    // A skinned clump (the hands of the cutscenes, the parachute) is laid
    // out as a clump loaded by name is, HAnim hierarchy and skin included.
    if (kind == ModelKind::kClump && document.data().skins_count > 0) {
        return cutscene::PlanNamedClump(document, record, error);
    }
    return BuildObjectTree(document, kind, asset.modelName, tree, error) &&
           (kind == ModelKind::kAtomic
                ? PlanAtomics(asset, damageable, document, tree, record, error)
                : PlanClumpParts(document, tree, asset.modelName, record, error));
}

// The record of a model: from its cooked file when the stream holds one
// planned for the same model info, else planned from the glb (the streamed
// copy, or the file).
bool ReadRecord(const registry::Asset& asset, ModelKind kind, void* modelInfo,
                game::RwStream* stream, model::ClumpRecord& record, bool& cooked,
                std::string& error) {
    const uint8_t* data = nullptr;
    size_t size = 0;
    if (!game::MemoryStreamBytes(stream, data, size)) {
        data = nullptr;
        size = 0;
    }
    const std::vector<uint8_t> check = CheckOf(modelInfo);
    cook::CookedView view;
    if (cook::ReadCooked(data, size, view) && view.kind == cook::Kind::kClump &&
        view.checkSize == check.size() &&
        std::memcmp(view.check, check.data(), check.size()) == 0) {
        core::ByteReader reader(view.payload, view.payloadSize);
        if (model::ReadClumpRecord(reader, record)) {
            cooked = true;
            return true;
        }
    }
    record = {};
    const model::GlbView glb =
        cook::IsCooked(data, size) ? model::GlbView{} : model::GlbInBuffer(data, size);
    return PlanRecord(asset, kind, check[1] != 0, glb, record, error);
}

std::vector<uint8_t> CookedRecord(void* modelInfo, const model::ClumpRecord& record) {
    std::vector<uint8_t> bytes;
    core::ByteWriter writer(bytes);
    model::WriteClumpRecord(record, writer);
    return cook::WriteCooked(cook::Kind::kClump, CheckOf(modelInfo), bytes);
}

// Builds the clump of a model's record; a record planned from the glb is
// cooked for the next time the model streams in.
game::RpClump* BuildClump(const registry::Asset& asset, ModelKind kind, int32_t modelId,
                          void* modelInfo, game::RwStream* stream) {
    model::ClumpRecord record;
    bool cooked = false;
    std::string error;
    game::RpClump* clump = ReadRecord(asset, kind, modelInfo, stream, record, cooked, error)
                               ? model::CreateClumpFromRecord(record, error)
                               : nullptr;
    if (!clump) {
        core::Log("%s: %s", asset.modelName.c_str(), error.c_str());
        return nullptr;
    }
    if (!cooked) {
        cook::SaveTarget(modelId, CookedRecord(modelInfo, record));
    }
    return clump;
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
    case registry::AssetType::kUpgrade:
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
    if (!asset || !modelInfo || !IsAtomicAsset(*asset)) {
        return false;
    }
    ModelKind kind = ModelKind::kAtomic;
    if (!KindOf(*asset, modelInfo, kind)) {
        core::Log("%s: model %d is not an atomic model", asset->modelName.c_str(), modelId);
        return false;
    }
    // Upgrade parts find their textures in vehicle.txd before their own
    // dictionary, as CFileLoader::LoadAtomicFile reads them.
    const bool vehicleTxdFirst = game::UsesCommonVehicleTxd(modelInfo);
    if (vehicleTxdFirst) {
        game::UseCommonVehicleTexDictionary();
    }
    game::RpClump* clump = BuildClump(*asset, kind, modelId, modelInfo, stream);
    if (vehicleTxdFirst) {
        game::StopUsingCommonVehicleTexDictionary();
    }
    if (!clump) {
        return false;
    }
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
    if (!asset || !modelInfo || IsAtomicAsset(*asset)) {
        return false;
    }
    ModelKind kind = ModelKind::kClump;
    if (!KindOf(*asset, modelInfo, kind)) {
        core::Log("%s: model %d is not a %s model", asset->modelName.c_str(), modelId,
                  kind == ModelKind::kWeapon ? "weapon" : "clump");
        return false;
    }
    game::RpClump* clump = BuildClump(*asset, kind, modelId, modelInfo, stream);
    if (!clump) {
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

std::vector<uint8_t> CookModel(int32_t modelId) {
    const registry::Asset* asset = ServedObject(modelId);
    void* modelInfo = asset ? game::ModelInfo(modelId) : nullptr;
    ModelKind kind = ModelKind::kAtomic;
    if (!modelInfo || !KindOf(*asset, modelInfo, kind)) {
        return {};
    }
    model::ClumpRecord record;
    std::string error;
    if (!PlanRecord(*asset, kind, game::IsDamageAtomicModel(modelInfo), {}, record, error)) {
        return {};
    }
    return CookedRecord(modelInfo, record);
}

}  // namespace object
