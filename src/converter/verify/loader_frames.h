#pragma once

#include "converter/convert/transform.h"
#include "converter/convert/vehicle_roles.h"
#include "converter/verify/model_state.h"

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
    convert::PartRole part;
    std::string renderPath;
    // The node carries an extras.gtasa object.
    bool gtasa = false;
    bool root = false;
    int parent = -1;
    // Relative to the parent, GTA axes.
    convert::Matrix4 local;
    // Index into the raw geometry list, in this node's space; -1 for none.
    int geometry = -1;
    // glTF node index, for node<N> and windscreen_n<N> names.
    int nodeIndex = -1;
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

// Applies the frame rules of the format (format.md 3.3, 3.4, 5.1): parts are
// the role nodes with one key plus their role-less descendants; the pivot
// becomes the part frame and every member mesh keeps its own atomic on its
// own frame, at identity under the pivot in collapsed parts; the main
// wheel's template goes to "wheel"; role-less nodes with extras.gtasa become
// frames named after them; dummies hang from their nearest frame, upgrade
// mounts from their part, extras from the chassis.
LoaderFrames BuildLoaderFrames(const std::vector<TreeNode>& nodes,
                               const std::vector<GeometryState>& geometries,
                               convert::VehicleClass vehicleClass, const std::string& modelName,
                               std::vector<std::string>& problems);

}
