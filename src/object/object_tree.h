#pragma once

#include "model/clump_builder.h"
#include "model/gltf_document.h"
#include "model/rigid_frames.h"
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

// A corona or effect node, or a breakable fragment mesh.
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
};

// Walks the subtree of the node with role "root" (format.md 5.3, 9, 10, 11).
// Atomic models: a mesh belongs to the damaged atomic when the nearest node
// at or above it that sets state says damaged, else to the atomic. Clump
// models and weapons: every node is a frame named after the node, its mesh
// the frame's atomic; the weapon's root frame is named after the model and
// its role frames after the role. Fails on a frame name the engine cannot
// hold (format.md 5.4).
bool BuildObjectTree(const model::GltfDocument& document, ModelKind kind,
                     const std::string& modelName, ObjectTree& tree, std::string& error);

// The RW frames of a clump model's tree (format.md 5.2): every frame keeps its
// node's transform relative to its parent frame, the root's own transform
// aside; the frames of animated objects keep position and rotation only, as
// the animation rebuilds them. Returns each frame's transform relative to the
// root, the space its meshes are baked into.
std::vector<model::Mat4> PlanClumpFrames(const model::GltfDocument& document,
                                         const ObjectTree& tree, bool animated,
                                         std::vector<model::FrameSpec>& frames,
                                         std::vector<model::RigidNode>& rigid);

}  // namespace object
