#include "converter/validate/vehicle_checks.h"

#include "model/mesh_data.h"
#include "vehicle/frame_names.h"
#include "vehicle/hierarchy_plan.h"
#include "vehicle/vehicle_collision.h"

namespace validate {
namespace {

constexpr size_t kMaxVertices = 65535;

// Role-less frames whose names the engine would misread get node<N> names
// from the loader (format.md 3.4).
void CheckRenamedFrames(const GlbCheck& glb, vehicle::VehicleClass vehicleClass,
                        const vehicle::VehicleTree& tree) {
    for (const vehicle::TreeNode& node : tree.nodes) {
        const model::NodeExtras& extras = glb.Document().Node(node.node);
        if (node.kind != vehicle::NodeKind::kRoleless || (!extras.present && !node.node->mesh)) {
            continue;
        }
        const bool alpha = extras.renderPath == "alpha";
        const std::string name = vehicle::RolelessFrameName(
            node.node->name, node.state, node.lod, alpha, node.gltfIndex, vehicleClass);
        const std::string wanted =
            model::StripBlenderSuffix(node.node->name ? node.node->name : "") +
            vehicle::StateSuffix(node.state, node.lod);
        const std::string numbered = "node" + std::to_string(node.gltfIndex);
        const bool renamed = name.find(numbered) != std::string::npos &&
                             wanted.find(numbered) == std::string::npos;
        const bool windscreen = name.find("windscreen_n") == 0 && wanted.find("windscreen") != 0;
        if (renamed || windscreen) {
            glb.Out().Warning(glb.Node(node.node),
                              "the loader names this frame " + name + " instead of " + wanted,
                              "use at most 23 characters with the state suffixes, no _ok, _dam, "
                              "_vlo, _l0, _nt or _dy inside the name (set state and lod "
                              "instead), no windscreen, toprotor, rearrotor or remap prefix and "
                              "no part name such as chassis");
        }
    }
}

void CheckAtomics(const GlbCheck& glb, const vehicle::VehiclePlan& plan, bool quiet) {
    for (const vehicle::AtomicPlan& atomic : plan.atomics) {
        model::MeshData mesh;
        std::string error;
        const cgltf_node* first = atomic.sources.front().node;
        const std::string frame = plan.frames[static_cast<size_t>(atomic.frame)].name;
        bool appended = true;
        for (const vehicle::MeshSource& source : atomic.sources) {
            appended = appended &&
                       model::AppendMesh(glb.Document(), source.node->mesh, source.bake, mesh,
                                         error);
        }
        if (!appended) {
            if (!quiet) {
                glb.Out().Error(glb.Node(first), "the loader rejects the mesh: " + error);
            }
            continue;
        }
        model::WeldVertices(mesh);
        if (mesh.positions.empty() || mesh.triangles.empty()) {
            glb.Out().Error(glb.Node(first), "the mesh of frame " + frame +
                                                 " has no triangles; the loader rejects the "
                                                 "whole vehicle",
                            "give the object faces or delete it");
        } else if (mesh.positions.size() > kMaxVertices) {
            glb.Out().Error(glb.Node(first), "frame " + frame + " gets " +
                                                 std::to_string(mesh.positions.size()) +
                                                 " vertices; a geometry holds at most 65535",
                            "split the mesh or reduce its vertices");
        }
    }
}

}  // namespace

void CheckVehiclePlan(const GlbCheck& glb, vehicle::VehicleClass vehicleClass,
                      const vehicle::VehicleTree& tree) {
    const bool quiet = glb.Out().AssetHasErrors();
    vehicle::VehiclePlan plan;
    std::string error;
    if (!vehicle::PlanVehicle(glb.Document(), tree, vehicleClass, glb.Subject().modelName, plan,
                              error)) {
        glb.Out().Error(glb.File(), "the loader rejects the vehicle: " + error);
        return;
    }
    CheckRenamedFrames(glb, vehicleClass, tree);
    ReportRigidFrames(glb, plan.rigid);
    CheckAtomics(glb, plan, quiet);
    std::vector<uint8_t> collision;
    if (!vehicle::BuildCollisionFile(tree, glb.Subject().modelName, collision, error) && !quiet) {
        glb.Out().Error(glb.File(), "the loader rejects the collision: " + error,
                        error.find("exceeds") != std::string::npos
                            ? "simplify the collision mesh or use spheres and boxes"
                            : std::string());
    }
}

}  // namespace validate
