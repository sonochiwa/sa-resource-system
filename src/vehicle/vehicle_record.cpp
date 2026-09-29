#include "vehicle/vehicle_record.h"

#include "core/byte_stream.h"
#include "core/log.h"
#include "vehicle/hierarchy_plan.h"
#include "vehicle/paintjobs.h"
#include "vehicle/vehicle_collision.h"
#include "vehicle/vehicle_effects.h"
#include "vehicle/vehicle_materials.h"
#include "vehicle/vehicle_tree.h"

#include <utility>

namespace vehicle {
namespace {

bool PlanAtomic(const model::GltfDocument& document, const AtomicPlan& plan,
                model::AtomicRecord& atomic, std::string& error) {
    model::MeshData& mesh = atomic.geometry.mesh;
    for (const MeshSource& source : plan.sources) {
        if (!model::AppendMesh(document, source.node->mesh, source.bake, mesh, error)) {
            return false;
        }
    }
    model::WeldVertices(mesh);
    atomic.frame = plan.frame;
    // Every member mesh has its own atomic; the first mesh decides as for world
    // objects. The engine gives vehicle atomics the car pipeline in any case.
    if (!plan.sources.empty()) {
        atomic.pipeline = document.Mesh(plan.sources.front().node->mesh).pipeline;
    }
    for (const cgltf_material* material : mesh.materials) {
        model::MaterialSpec spec = model::DescribeMaterial(document, material);
        if (material) {
            ApplyVehicleConventions(document.Material(material), spec);
        }
        atomic.matFx = atomic.matFx || model::NeedsMatFx(spec);
        atomic.geometry.materials.push_back(std::move(spec));
    }
    model::StripGltfLinks(mesh);
    return true;
}

}  // namespace

bool PlanVehicleRecord(const model::GltfDocument& document, VehicleClass vehicleClass,
                       const std::string& modelName, VehicleRecord& record, std::string& error) {
    VehicleTree tree;
    VehiclePlan plan;
    if (!BuildVehicleTree(document, vehicleClass, tree, error) ||
        !PlanVehicle(document, tree, vehicleClass, modelName, plan, error) ||
        !BuildCollisionFile(tree, modelName, record.collision, error)) {
        return false;
    }
    model::LogRigid(modelName, plan.rigid);
    std::vector<uint8_t> effects = BuildEffectStream(tree);
    record.clump.atomics.resize(plan.atomics.size());
    for (size_t i = 0; i < plan.atomics.size(); ++i) {
        if (!PlanAtomic(document, plan.atomics[i], record.clump.atomics[i], error)) {
            return false;
        }
    }
    if (plan.effectAtomic >= 0) {
        record.clump.atomics[static_cast<size_t>(plan.effectAtomic)].geometry.effects =
            std::move(effects);
    } else if (!effects.empty()) {
        core::Log("2dfx dropped: the model has no atomic to carry them");
    }
    record.clump.frames = std::move(plan.frames);
    record.paintjobs = static_cast<uint32_t>(PaintjobImages(document).size());
    return true;
}

std::vector<uint8_t> WriteVehicleRecord(const VehicleRecord& record) {
    std::vector<uint8_t> bytes;
    core::ByteWriter writer(bytes);
    model::WriteClumpRecord(record.clump, writer);
    writer.Array(record.collision);
    writer.Value(record.paintjobs);
    return bytes;
}

bool ReadVehicleRecord(const uint8_t* data, size_t size, VehicleRecord& record) {
    core::ByteReader reader(data, size);
    return model::ReadClumpRecord(reader, record.clump) && reader.Array(record.collision) &&
           reader.Value(record.paintjobs);
}

}  // namespace vehicle
