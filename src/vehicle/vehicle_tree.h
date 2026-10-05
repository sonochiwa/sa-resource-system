#pragma once

#include "model/gltf_document.h"
#include "model/transform.h"
#include "vehicle/vehicle_classes.h"

#include <map>
#include <string>
#include <vector>

namespace vehicle {

enum class NodeKind { kRoot, kPart, kDummy, kMount, kExtra, kRoleless };

// A node of the model subtree that is not a data node.
struct TreeNode {
    const cgltf_node* node;
    // Tree index of the parent; -1 for the root.
    int parent;
    NodeKind kind;
    // Tree index of the nearest role node at or above this one, -1 for none.
    int owner;
    // State and lod after inheritance (format.md 5.3).
    std::string state;
    std::string lod;
    // Relative to the root, GTA axes.
    model::Mat4 world;
};

// A corona or effect node, consumed as data.
struct DataNode {
    const cgltf_node* node;
    model::Mat4 world;
};

struct VehicleTree {
    // Parents come before their children; nodes[0] is the root.
    std::vector<TreeNode> nodes;
    // Pivot of every part key (format.md 7.1), as a tree index.
    std::map<std::string, int> pivots;
    // Corona and effect nodes in tree order.
    std::vector<DataNode> effects;
};

// Walks the subtree of the node with role "root": classifies every node,
// resolves state and lod inheritance and chooses the pivot of each part.
// Fails on a missing or second root, a role the class table does not have
// and two role nodes with one key, state and lod.
bool BuildVehicleTree(const model::GltfDocument& document, VehicleClass vehicleClass,
                      VehicleTree& tree, std::string& error);

// Part key of a role node: role, side, index and motion.
std::string PartKey(const model::NodeExtras& extras);

}  // namespace vehicle
