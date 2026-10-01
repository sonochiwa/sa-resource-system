#include "cutscene/clump_loader.h"

#include "cutscene/clump_plan.h"
#include "model/mesh_data.h"
#include "model/record_clump.h"
#include "ped/skin_stream.h"
#include "vehicle/vehicle_materials.h"

#include <utility>
#include <vector>

namespace cutscene {
namespace {

bool PlanSkin(const model::MeshData& mesh, const ClumpPlan& plan, std::vector<uint8_t>& skin,
              std::string& error) {
    std::vector<uint8_t> boneOfJoint;
    for (size_t j = 0; j < plan.inverseBinds.size(); ++j) {
        boneOfJoint.push_back(static_cast<uint8_t>(j));
    }
    return ped::SkinStream(mesh, boneOfJoint, plan.inverseBinds, plan.inverseBindWords, skin,
                           error);
}

bool PlanAtomic(const model::GltfDocument& document, const ClumpPlan& plan,
                const AtomicPlan& source, model::AtomicRecord& atomic, std::string& error) {
    model::MeshData& mesh = atomic.geometry.mesh;
    if (!model::AppendMesh(document, source.node->mesh, source.bake, mesh, error)) {
        return false;
    }
    model::WeldVertices(mesh);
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
        atomic.matFx = atomic.matFx || model::NeedsMatFx(spec);
        atomic.geometry.materials.push_back(std::move(spec));
    }
    if (source.skinned && !PlanSkin(mesh, plan, atomic.geometry.skin, error)) {
        return false;
    }
    model::StripGltfLinks(mesh);
    atomic.frame = source.frame;
    atomic.skinned = source.skinned;
    atomic.pipeline = document.Mesh(source.node->mesh).pipeline;
    return true;
}

}  // namespace

bool PlanNamedClump(const model::GltfDocument& document, model::ClumpRecord& record,
                    std::string& error) {
    ClumpPlan plan;
    if (!PlanClump(document, plan, error)) {
        return false;
    }
    record.atomics.resize(plan.atomics.size());
    for (size_t i = 0; i < plan.atomics.size(); ++i) {
        if (!PlanAtomic(document, plan, plan.atomics[i], record.atomics[i], error)) {
            return false;
        }
    }
    record.frames = std::move(plan.frames);
    return true;
}

game::RpClump* BuildNamedClump(const model::GltfDocument& document, std::string& error) {
    model::ClumpRecord record;
    if (!PlanNamedClump(document, record, error)) {
        return nullptr;
    }
    game::RpClump* clump = model::CreateClumpFromRecord(record, error);
    if (!clump && error.empty()) {
        error = "the clump could not be created";
    }
    return clump;
}

}  // namespace cutscene
