#include "converter/validate/vehicle_checks.h"

#include "model/mesh_data.h"
#include "vehicle/frame_names.h"
#include "vehicle/hierarchy_plan.h"
#include "vehicle/vehicle_collision.h"

namespace validate {
namespace {

constexpr size_t kMaxVertices = 65535;

// Role-less frames whose names the engine would take for a frame of its
// table or a render prefix get "~" in front from the loader (format.md 5.4).
void CheckRenamedFrames(const GlbCheck& glb, vehicle::VehicleClass vehicleClass,
                        const vehicle::VehicleTree& tree) {
    for (const vehicle::TreeNode& node : tree.nodes) {
        const model::NodeExtras& extras = glb.Document().Node(node.node);
        if (node.kind != vehicle::NodeKind::kRoleless || extras.renderPath == "alpha") {
            continue;
        }
        std::string name;
        std::string error;
        const std::string wanted =
            model::StripBlenderSuffix(node.node->name ? node.node->name : "") +
            vehicle::StateSuffix(node.state, node.lod);
        if (vehicle::RolelessFrameName(node.node->name, node.state, node.lod, false,
                                       vehicleClass, name, error) &&
            name != wanted) {
            glb.Out().Warning(glb.Node(node.node),
                              "the loader names this frame " + name + " instead of " + wanted +
                                  ": the engine would take " + wanted +
                                  " for a frame it looks up or a render prefix",
                              "rename the node: no part, dummy or mount frame name, no "
                              "windscreen prefix (set renderPath alpha instead) and no rotor "
                              "prefix on helicopters");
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
