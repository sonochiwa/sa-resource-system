#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/transform.h"
#include "model/extras.h"
#include "vehicle/vehicle_classes.h"

#include <string>
#include <vector>

namespace convert {

// What one vanilla frame becomes in the glb: every frame keeps a node.
struct FramePlan {
    // Role fields, or for a role-less node its state and lod as the engine
    // reads them from the name (vehicle::ReadStateAndLod).
    model::NodeExtras part;
    bool root = false;
    // "alpha" when the engine gives the frame's atomic the alpha pass by its
    // windscreen name prefix.
    std::string renderPath;
    // Below a damageable pivot or the main wheel: the engine collapses the
    // frame into the pivot and discards its transform, so the node is written
    // at identity.
    bool collapsed = false;
    // The pivot of the main wheel, whose first atomic the engine clones.
    bool mainWheel = false;
    // Frame of the nearest ancestor with a role (the part it belongs to), or -1.
    int partFrame = -1;
    // glTF node name: the vanilla name, without the suffixes that became
    // state and lod where the loader gives them back (vehicle::VanillaNodeName).
    std::string nodeName;
    // Local transform written for the node, GTA axes.
    Matrix4 local;
    // The frame whose node holds this frame's node, when it is not the
    // frame's parent: an extra hangs from frame ID 1 or the root, where the
    // engine puts it (CVehicleModelInfo::CreateInstance); -1 otherwise.
    int nodeParent = -1;
};

// Plans every frame of a vehicle DFF (format.md 7.1). Notes collect
// conversions that change the vanilla structure, one line each.
bool PlanFrames(const SourceModel& model, vehicle::VehicleClass vehicleClass,
                const std::string& modelName, std::vector<FramePlan>& plans,
                std::vector<std::string>& notes, std::string& error);

// Child frame indices of every frame, in stream order.
std::vector<std::vector<int>> FrameChildren(const SourceModel& model);

// Child frame indices in the order the converter writes their nodes: stream
// order, except that below the main wheel pivot the branch that leads to the
// atomic the engine clones comes first, so it is the part's first mesh in
// node order (the loader's wheel template, format.md 7.1), and extras hang
// from their node parent (FramePlan::nodeParent).
std::vector<std::vector<int>> NodeChildren(const SourceModel& model,
                                           const std::vector<FramePlan>& plans);

// The atomic attached to each frame, or -1.
std::vector<int> FrameAtomics(const SourceModel& model);

}
