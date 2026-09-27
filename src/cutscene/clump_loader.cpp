#include "cutscene/clump_loader.h"

#include "cutscene/clump_plan.h"
#include "game/game_api.h"
#include "game/rw_api.h"
#include "model/clump_builder.h"
#include "model/geometry_builder.h"
#include "model/mesh_data.h"
#include "ped/skin_stream.h"
#include "vehicle/vehicle_materials.h"

#include <vector>

namespace cutscene {
namespace {

void ReleaseGeometries(std::vector<model::AtomicSpec>& atomics) {
    for (const model::AtomicSpec& atomic : atomics) {
        game::RpGeometryDestroy(atomic.geometry);
    }
    atomics.clear();
}

bool AttachSkin(const model::MeshData& mesh, const ClumpPlan& plan, game::RpGeometry* geometry,
                std::string& error) {
    std::vector<uint8_t> boneOfJoint;
    for (size_t j = 0; j < plan.inverseBinds.size(); ++j) {
        boneOfJoint.push_back(static_cast<uint8_t>(j));
    }
    std::vector<uint8_t> skin;
    if (!ped::SkinStream(mesh, boneOfJoint, plan.inverseBinds, skin, error)) {
        return false;
    }
    game::ReadSkinPlugin(geometry, skin.data(), static_cast<uint32_t>(skin.size()));
    if (!game::RpSkinGeometryGetSkin(geometry)) {
        error = "the skin plugin rejected the skin data";
        return false;
    }
    return true;
}

bool BuildAtomic(const model::GltfDocument& document, const ClumpPlan& plan,
                 const AtomicPlan& source, model::AtomicSpec& atomic, std::string& error) {
    model::MeshData mesh;
    if (!model::AppendMesh(document, source.node->mesh, source.bake, mesh, error)) {
        return false;
    }
    model::WeldVertices(mesh);
    std::vector<model::MaterialSpec> materials;
    bool matFx = false;
    for (const cgltf_material* material : mesh.materials) {
        model::MaterialSpec spec = model::DescribeMaterial(document, material);
        if (material) {
            vehicle::ApplyVehicleConventions(document.Material(material), spec);
        }
        // Only vehicles get the white wave texture for an env map without one;
        // a DFF of a clump leaves it empty.
        if (spec.envMap.texture.empty()) {
            spec.envTexture.clear();
        }
        spec.engineReflectionDefaults = true;
        matFx = matFx || spec.envMap.present;
        materials.push_back(std::move(spec));
    }
    game::RpGeometry* geometry = model::CreateGeometry(mesh, materials, error);
    if (!geometry) {
        return false;
    }
    if (source.skinned && !AttachSkin(mesh, plan, geometry, error)) {
        game::RpGeometryDestroy(geometry);
        return false;
    }
    atomic = {source.frame, geometry, matFx};
    atomic.skinned = source.skinned;
    atomic.pipeline = document.Mesh(source.node->mesh).pipeline;
    return true;
}

}  // namespace

game::RpClump* BuildNamedClump(const model::GltfDocument& document, std::string& error) {
    ClumpPlan plan;
    if (!PlanClump(document, plan, error)) {
        return nullptr;
    }
    std::vector<model::AtomicSpec> atomics;
    for (const AtomicPlan& source : plan.atomics) {
        model::AtomicSpec atomic = {};
        if (!BuildAtomic(document, plan, source, atomic, error)) {
            ReleaseGeometries(atomics);
            return nullptr;
        }
        atomics.push_back(atomic);
    }
    game::RpClump* clump = model::CreateClump(plan.frames, atomics);
    if (!clump) {
        error = "the clump could not be created";
    }
    return clump;
}

}  // namespace cutscene
