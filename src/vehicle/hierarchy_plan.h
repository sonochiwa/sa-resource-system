#pragma once

#include "model/clump_builder.h"
#include "model/gltf_document.h"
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
};

// Lays out the RW frame tree of a vehicle (format.md 3.3, 5.1): the pivot of
// each part becomes the part frame, member meshes merge by state, lod and
// render path into canonical member frames at identity under it, role-less
// nodes with extras.gtasa become frames, dummies hang from their nearest
// frame, upgrade mounts from their part and extras from the chassis.
bool PlanVehicle(const model::GltfDocument& document, const VehicleTree& tree,
                 VehicleClass vehicleClass, const std::string& modelName, VehiclePlan& plan,
                 std::string& error);

}  // namespace vehicle
