#pragma once

#include "model/clump_builder.h"
#include "model/gltf_document.h"
#include "model/transform.h"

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
};

// Lays out the RW frame tree of an automobile: vanilla frame names from the
// roles, part frames under their nearest ancestor part, members of a part
// baked into its pivot frame, extras under the chassis, upgrade mounts under
// the nearest part with a component ID (format.md sections 3.3 and 5).
bool PlanAutomobile(const model::GltfDocument& document, const std::string& modelName,
                    VehiclePlan& plan, std::string& error);

}  // namespace vehicle
