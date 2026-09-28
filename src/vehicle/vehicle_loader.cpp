#include "vehicle/vehicle_loader.h"

#include "core/log.h"
#include "core/module.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/rw_api.h"
#include "model/clump_builder.h"
#include "model/geometry_builder.h"
#include "model/gltf_document.h"
#include "texture/txd_builder.h"
#include "vehicle/hierarchy_plan.h"
#include "vehicle/paintjobs.h"
#include "vehicle/vehicle_collision.h"
#include "vehicle/vehicle_effects.h"
#include "vehicle/vehicle_materials.h"
#include "vehicle/vehicle_tree.h"
#include "vfs/content_index.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace vehicle {
namespace {

// Palette indices are bytes; the engine keeps eight combinations.
constexpr int kMaxPaletteIndex = 255;

std::set<int32_t> g_loadedFromAsset;

void ReleaseGeometries(std::vector<model::AtomicSpec>& atomics) {
    for (const model::AtomicSpec& atomic : atomics) {
        game::RpGeometryDestroy(atomic.geometry);
    }
    atomics.clear();
}

bool BuildAtomic(const model::GltfDocument& document, const AtomicPlan& plan,
                 const std::vector<uint8_t>& effects, model::AtomicSpec& atomic,
                 std::string& error) {
    model::MeshData mesh;
    for (const MeshSource& source : plan.sources) {
        if (!model::AppendMesh(document, source.node->mesh, source.bake, mesh, error)) {
            return false;
        }
    }
    model::WeldVertices(mesh);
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
    if (!effects.empty()) {
        game::Read2dEffectPlugin(geometry, effects.data(), static_cast<uint32_t>(effects.size()));
    }
    atomic = {plan.frame, geometry, matFx};
    // Every member mesh has its own atomic; the first mesh decides as for world
    // objects. The engine gives vehicle atomics the car pipeline in any case.
    if (!plan.sources.empty()) {
        atomic.pipeline = document.Mesh(plan.sources.front().node->mesh).pipeline;
    }
    return true;
}

// Runs while FindTextureCB is installed, so texture names resolve from
// vehicle.txd first and then from the model's own dictionary.
game::RpClump* BuildClump(const model::GltfDocument& document, const VehicleTree& tree,
                          const VehiclePlan& plan, std::string& error) {
    static const std::vector<uint8_t> kNoEffects;
    const std::vector<uint8_t> effects = BuildEffectStream(tree);
    std::vector<model::AtomicSpec> atomics;
    for (size_t i = 0; i < plan.atomics.size(); ++i) {
        const bool carriesEffects = static_cast<int>(i) == plan.effectAtomic;
        model::AtomicSpec atomic = {};
        const std::vector<uint8_t>& atomicEffects = carriesEffects ? effects : kNoEffects;
        if (!BuildAtomic(document, plan.atomics[i], atomicEffects, atomic, error)) {
            ReleaseGeometries(atomics);
            return nullptr;
        }
        atomics.push_back(atomic);
    }
    if (!effects.empty() && plan.effectAtomic < 0) {
        core::Log("2dfx dropped: the model has no atomic to carry them");
    }
    return model::CreateClump(plan.frames, atomics);
}

// The model info of an asset: a vehicle whose IDE type is the manifest's class.
void* SupportedModelInfo(const vfs::VehicleAsset& asset, VehicleClass& vehicleClass) {
    void* modelInfo = game::ModelInfo(asset.legacyId);
    if (!modelInfo || !game::IsVehicleModel(modelInfo)) {
        return nullptr;
    }
    if (!ClassFromManifest(asset.vehicleType, vehicleClass) ||
        static_cast<int32_t>(vehicleClass) != game::VehicleType(modelInfo)) {
        core::Log("%s: vehicleType %s does not match the vehicles.ide type",
                  asset.modelName.c_str(), asset.vehicleType.c_str());
        return nullptr;
    }
    return modelInfo;
}

// Manifest colours replace carcols.dat; the engine keeps eight combinations.
void ApplyColours(const vfs::VehicleAsset& asset, void* modelInfo) {
    if (asset.colors.empty()) {
        return;
    }
    if (asset.colors.size() > game::kVehicleColourSlots) {
        core::Log("%s: %u colour combinations; the engine keeps the first eight",
                  asset.modelName.c_str(), static_cast<unsigned>(asset.colors.size()));
    }
    uint8_t combinations[game::kVehicleColourSlots][4] = {};
    const size_t count = std::min(asset.colors.size(), game::kVehicleColourSlots);
    for (size_t i = 0; i < count; ++i) {
        const std::vector<int>& colours = asset.colors[i];
        for (size_t slot = 0; slot < colours.size() && slot < 4; ++slot) {
            combinations[i][slot] =
                static_cast<uint8_t>(std::clamp(colours[slot], 0, kMaxPaletteIndex));
        }
    }
    game::SetVehicleColours(modelInfo, combinations, count);
}

bool BuildModel(const vfs::VehicleAsset& asset, VehicleClass vehicleClass,
                const model::GltfDocument& document, game::RpClump*& clump,
                std::vector<uint8_t>& collision, std::string& error) {
    VehicleTree tree;
    VehiclePlan plan;
    if (!BuildVehicleTree(document, vehicleClass, tree, error) ||
        !PlanVehicle(document, tree, vehicleClass, asset.modelName, plan, error) ||
        !BuildCollisionFile(tree, asset.modelName, collision, error)) {
        return false;
    }
    game::UseCommonVehicleTexDictionary();
    clump = BuildClump(document, tree, plan, error);
    game::StopUsingCommonVehicleTexDictionary();
    if (clump) {
        core::Log("%s: %u frames, %u atomics", asset.modelName.c_str(),
                  static_cast<unsigned>(plan.frames.size()),
                  static_cast<unsigned>(plan.atomics.size()));
    }
    return clump != nullptr;
}

bool FoundInVehicleTxd(const std::string& name) {
    game::RwTexDictionary* dictionary = game::VehicleTxd();
    return dictionary && game::RwTexDictionaryFindNamedTexture(dictionary, name.c_str());
}

texture::DictionarySource SourceOf(const vfs::VehicleAsset& asset) {
    texture::DictionarySource source;
    source.glbDirectory = asset.directory;
    source.contentRoot = vfs::ContentRoot();
    source.providedElsewhere = FoundInVehicleTxd;
    return source;
}

std::vector<uint8_t> PaintjobDictionary(const vfs::VehicleAsset& asset,
                                        const model::GltfDocument& document, size_t index) {
    const std::vector<const cgltf_image*> images = PaintjobImages(document);
    if (index >= images.size() || !images[index]) {
        return {};
    }
    return texture::BuildImageDictionary(document, *images[index], SourceOf(asset));
}

}  // namespace

bool LoadClump(game::RwStream* stream, int32_t modelId) {
    g_loadedFromAsset.erase(modelId);
    const vfs::VehicleAsset* asset = vfs::FindVehicle(modelId);
    VehicleClass vehicleClass = VehicleClass::kAutomobile;
    void* modelInfo = asset ? SupportedModelInfo(*asset, vehicleClass) : nullptr;
    if (!modelInfo || !stream) {
        return false;
    }
    model::GltfDocument document;
    game::RpClump* clump = nullptr;
    std::vector<uint8_t> collision;
    std::string error;
    if (!document.Load(asset->glbPath, error) ||
        !BuildModel(*asset, vehicleClass, document, clump, collision, error)) {
        core::Log("%s: %s; loading the DFF instead", asset->modelName.c_str(), error.c_str());
        return false;
    }
    // The DFF reader builds the collision before SetClump runs.
    game::ReadVehicleCollision(modelInfo, collision.data(),
                               static_cast<uint32_t>(collision.size()));
    ApplyColours(*asset, modelInfo);
    AssignPaintjobSlots(modelInfo, PaintjobImages(document).size(), asset->modelName.c_str());
    game::SetModelClump(modelInfo, clump);
    if (modelId == game::kJourneyModelId) {
        game::SetVehicleDoorCount(modelInfo, game::kJourneyDoors);
    }
    g_loadedFromAsset.insert(modelId);
    core::Log("%s: model %d loaded from %s", asset->modelName.c_str(), modelId,
              core::Narrow(asset->glbPath).c_str());
    return true;
}

bool LoadedFromAsset(int32_t modelId) {
    return g_loadedFromAsset.count(modelId) != 0;
}

std::vector<uint8_t> BuildTxd(int32_t txdIndex) {
    for (const vfs::VehicleAsset& asset : vfs::Vehicles()) {
        VehicleClass vehicleClass = VehicleClass::kAutomobile;
        void* modelInfo = game::ModelInfo(asset.legacyId);
        if (!modelInfo || !SupportedModelInfo(asset, vehicleClass)) {
            continue;
        }
        size_t paintjob = game::kVehicleRemapCount;
        for (size_t i = 0; i < game::kVehicleRemapCount; ++i) {
            paintjob = game::RemapTxdSlot(modelInfo, i) == txdIndex ? i : paintjob;
        }
        const bool own = game::ModelTxdIndex(modelInfo) == txdIndex;
        if (!own && paintjob == game::kVehicleRemapCount) {
            continue;
        }
        model::GltfDocument document;
        std::string error;
        if (!document.Load(asset.glbPath, error)) {
            core::Log("%s: %s; loading the TXD instead", asset.modelName.c_str(), error.c_str());
            return {};
        }
        if (!own) {
            return PaintjobDictionary(asset, document, paintjob);
        }
        texture::DictionarySource source = SourceOf(asset);
        source.excluded = PaintjobImages(document);
        source.copies = ConventionCopies(document, source.providedElsewhere);
        core::Log("%s: texture dictionary %d built from the asset", asset.modelName.c_str(),
                  txdIndex);
        return texture::BuildDictionary(document, source);
    }
    return {};
}

}  // namespace vehicle
