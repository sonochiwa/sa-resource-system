#pragma once

#include "converter/convert/transform.h"
#include "converter/convert/vehicle_roles.h"
#include "converter/verify/model_state.h"

#include <string>
#include <vector>

namespace verify {

// One node of a model tree before the loader's frame rules apply: a vanilla
// frame, or a glb node with its extras.gtasa.
struct TreeNode {
    // Vanilla frame name, or the glTF node name without Blender's ".001".
    std::string name;
    convert::PartRole part;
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
    // For every tree node, the frame it became or was merged into; empty
    // when it produced no frame.
    std::vector<std::string> nodeFrames;
    // For every tree node, why the rules dropped its mesh or renamed it; empty otherwise.
    std::vector<std::string> nodeNotes;
};

// Applies the frame rules of the format (spec 3.3, 3.5, 5.1, 5.2): a part is
// every node with one role, side, index and motion; its pivot frame gets the
// table name and the nearest ancestor part (else the root) as parent; member
// meshes merge per state and lod into the pivot frame or a child frame
// <stem>_ok, _dam or _vlo with their transforms baked in; a wheel's or bike
// chassis's own mesh goes to the "wheel"/"chassis" child frame, and meshes on
// other wheels of classes with a main wheel are ignored; dummies hang from the
// root, upgrade mounts from their part, extras from the chassis. A role-less
// name the loader rewrites to node<N> is returned as "node<name>".
LoaderFrames BuildLoaderFrames(const std::vector<TreeNode>& nodes,
                               const std::vector<GeometryState>& geometries,
                               convert::VehicleClass vehicleClass, const std::string& modelName,
                               std::vector<std::string>& problems);

}
