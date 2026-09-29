#pragma once

#include "model/gltf_document.h"
#include "model/transform.h"

#include <string>
#include <vector>

namespace object {

enum class ModelKind {
    kAtomic,
    kClump,
    kWeapon,
};

// A node that becomes an RW frame of a clump model (format.md 3.3).
struct FrameNode {
    const cgltf_node* node;
    std::string name;
    // Index of the parent frame; -1 for the clump root.
    int parent;
    // Relative to the root, GTA axes.
    model::Mat4 world;
};

// A mesh and the atomic it belongs to.
struct MeshNode {
    const cgltf_node* node;
    // Relative to the root, GTA axes.
    model::Mat4 world;
    // objs and tobj: 0 the model's atomic, 1 the damaged atomic. Clumps:
    // the frame index.
    int owner;
};

// A collision, corona or effect node, or a breakable fragment mesh.
struct DataNode {
    const cgltf_node* node;
    model::Mat4 world;
    // Breakable: 0 below the model's atomic, 1 below the damaged atomic.
    int owner;
};

struct ObjectTree {
    std::vector<FrameNode> frames;
    std::vector<MeshNode> meshes;
    std::vector<DataNode> effects;
    std::vector<DataNode> breakables;
    std::vector<DataNode> collisions;
};

// Walks the subtree of the node with role "root" (format.md 3.3, 6.3, 6.4,
// 7). Atomic models: a mesh belongs to the damaged atomic when the nearest
// node at or above it that sets state says damaged, else to the atomic.
// Clump models: every node of animated objects and clumps is a frame named
// after the node; weapon nodes are frames when they have a role, gtasa
// extras or a mesh, and the weapon's root frame is named after the model.
bool BuildObjectTree(const model::GltfDocument& document, ModelKind kind,
                     const std::string& modelName, ObjectTree& tree, std::string& error);

}  // namespace object
