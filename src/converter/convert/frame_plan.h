#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/transform.h"
#include "converter/convert/vehicle_roles.h"

#include <string>
#include <vector>

namespace convert {

// What one vanilla frame becomes in the glb: every frame keeps a node.
struct FramePlan {
    // Role fields, or for a role-less node its state and lod from the
    // engine's substring rule.
    PartRole part;
    bool root = false;
    // "alpha" when the engine gives the frame's atomic the alpha pass by its
    // windscreen name prefix.
    std::string renderPath;
    // Below a damageable pivot or the main wheel: the engine collapses the
    // frame into the pivot and discards its transform, so the node is written
    // at identity.
    bool collapsed = false;
    // Frame of the nearest ancestor with a role (the part it belongs to), or -1.
    int partFrame = -1;
    // glTF node name: the vanilla name, without the suffixes that became
    // state and lod.
    std::string nodeName;
    // Local transform written for the node, GTA axes.
    Matrix4 local;
};

// Plans every frame of a vehicle DFF (format.md 5.1). Notes collect
// conversions that change the vanilla structure, one line each.
bool PlanFrames(const SourceModel& model, VehicleClass vehicleClass, const std::string& modelName,
                std::vector<FramePlan>& plans, std::vector<std::string>& notes,
                std::string& error);

// Child frame indices of every frame, in stream order.
std::vector<std::vector<int>> FrameChildren(const SourceModel& model);

// The atomic attached to each frame, or -1.
std::vector<int> FrameAtomics(const SourceModel& model);

}
