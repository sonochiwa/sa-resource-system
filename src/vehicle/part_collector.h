#pragma once

#include "model/gltf_document.h"
#include "model/transform.h"
#include "vehicle/role_table.h"

#include <map>
#include <string>
#include <vector>

namespace vehicle {

enum class PartKind { kComponent, kDummy, kUpgrade, kExtra, kLoose };

// A set of nodes that share role, side, index and motion (format.md section
// 1), or a single role-less node outside every part.
struct Part {
    PartKind kind = PartKind::kComponent;
    std::string key;
    PartName name;
    // Name of the pivot frame.
    std::string frameName;
    int extraIndex = 0;
    // Nodes carrying the role; the pivot is chosen among them.
    std::vector<const cgltf_node*> roleNodes;
    // The part enclosing this one in the glTF tree, or -1.
    int parentPart = -1;
    // Mesh nodes by "state|lod".
    std::map<std::string, std::vector<const cgltf_node*>> members;
};

struct PartSet {
    const cgltf_node* root = nullptr;
    std::vector<Part> parts;
    // Transform of every node relative to the root, GTA axes, by node index.
    std::vector<model::Mat4> nodeTransforms;
};

// Walks the tree below the node with role "root" and groups the automobile
// parts. Fails on a missing or second root and on roles, sides or indices
// the automobile table does not have.
bool CollectParts(const model::GltfDocument& document, PartSet& set, std::string& error);

// "state|lod" of a member group.
std::string MemberKey(const std::string& state, const std::string& lod);

}  // namespace vehicle
