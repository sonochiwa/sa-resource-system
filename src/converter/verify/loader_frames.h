#pragma once

#include "converter/convert/transform.h"
#include "converter/verify/model_state.h"
#include "model/extras.h"
#include "vehicle/vehicle_classes.h"

#include <string>
#include <vector>

namespace verify {

// One node of a model tree before the loader's frame rules apply: a vanilla
// frame, or a glb node with its extras.gtasa. Data nodes (collision, 2dfx)
// and transform-only nodes are not part of the tree.
struct TreeNode {
    // Vanilla frame name without its convention suffixes, or the glTF node
    // name without Blender's ".001".
    std::string name;
    // Role fields and the node's own state and lod.
    model::NodeExtras part;
    std::string renderPath;
    bool root = false;
    int parent = -1;
    // Relative to the parent, GTA axes.
    convert::Matrix4 local;
    // Index into the raw geometry list, in this node's space; -1 for none.
    int geometry = -1;
};

struct LoaderFrames {
    std::vector<FrameState> frames;
    std::vector<GeometryState> geometries;
    // For every tree node, the frame it became or whose atomic took its mesh;
    // empty when it produced neither.
    std::vector<std::string> nodeFrames;
    // For every tree node, why the rules dropped its mesh; empty otherwise.
    std::vector<std::string> nodeNotes;
};

// Applies the frame rules of the format (format.md 5.3, 5.4, 7.1): parts are
// the role nodes with one key plus their role-less descendants; the pivot
// becomes the part frame and every member mesh keeps its own atomic on its
// own frame, at identity under the pivot in collapsed parts; the main
// wheel's template goes to "wheel"; every other role-less node becomes a
// frame named after it, except a mesh below a dummy, mount or extra; dummies
// hang from their nearest frame, upgrade mounts from their part, extras from
// the chassis.
LoaderFrames BuildLoaderFrames(const std::vector<TreeNode>& nodes,
                               const std::vector<GeometryState>& geometries,
                               vehicle::VehicleClass vehicleClass, const std::string& modelName,
                               std::vector<std::string>& problems);

}
