#pragma once

#include "model/clump_builder.h"
#include "model/gltf_document.h"
#include "model/rigid_frames.h"
#include "model/transform.h"
#include "vehicle/vehicle_classes.h"
#include "vehicle/vehicle_tree.h"

#include <string>
#include <vector>

namespace vehicle {

struct MeshSource {
    const cgltf_node* node;
    // From the mesh node's space into its frame's space, GTA axes.
    model::Mat4 bake;
};

struct AtomicPlan {
    int frame;
    std::vector<MeshSource> sources;
};

struct VehiclePlan {
    std::vector<model::FrameSpec> frames;
    std::vector<AtomicPlan> atomics;
    // The atomic that carries the model's 2dfx, or -1.
    int effectAtomic = -1;
    // Nodes whose scale or shear the plan took from their frame.
    std::vector<model::RigidNode> rigid;
    // Member frames of collapsed parts, which CVehicleModelInfo::
    // PreprocessHierarchy destroys after moving their atomics to the part
    // frame, and extra frames, which it takes out of the hierarchy.
    std::vector<int> collapsedFrames;
    std::vector<int> extraFrames;
};

// Lays out the RW frame tree of a vehicle (format.md 5.2, 5.3, 7.1): the
// pivot of each part becomes the part frame with its position and rotation,
// member meshes merge by state, lod and render path into canonical member
// frames at identity under it in collapsed parts, every other role-less node
// becomes a frame with its full transform except a mesh below a dummy, mount
// or extra, dummies hang from their nearest frame, upgrade mounts (position
// and rotation) from their part and extras from the chassis. Fails on a frame
// name the engine cannot hold (format.md 5.4).
bool PlanVehicle(const model::GltfDocument& document, const VehicleTree& tree,
                 VehicleClass vehicleClass, const std::string& modelName, VehiclePlan& plan,
                 std::string& error);

}  // namespace vehicle
