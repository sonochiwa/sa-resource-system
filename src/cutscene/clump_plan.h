#pragma once

#include "model/clump_builder.h"
#include "model/gltf_document.h"
#include "model/transform.h"
#include "ped/skin_stream.h"

#include <string>
#include <vector>

// A clump glb (format.md 9.3, models loaded by name) laid out as the frames,
// HAnim hierarchy and atomics of the DFF it replaces.
namespace cutscene {

struct AtomicPlan {
    const cgltf_node* node = nullptr;
    int frame = 0;
    // From the mesh node's space into its frame's, GTA axes; identity for a
    // skinned mesh, whose vertices are in bind space.
    model::Mat4 bake = model::Identity();
    bool skinned = false;
};

struct ClumpPlan {
    // The clump root (unnamed) first, then every frame after its parent.
    std::vector<model::FrameSpec> frames;
    std::vector<AtomicPlan> atomics;
    // The skin whose joints are the HAnim nodes in order, or nullptr.
    const cgltf_skin* skin = nullptr;
    // Its inverse bind matrices in GTA axes, when a mesh is skinned, and their
    // flag and pad words from the joints' extras.
    std::vector<model::Mat4> inverseBinds;
    std::vector<ped::MatrixWords> inverseBindWords;
    // The mesh-only leaves below a joint, read as meshes of the joint's frame,
    // and the role breakable nodes, which the clump ignores (format.md 5.3).
    std::vector<const cgltf_node*> boneMeshes;
    std::vector<const cgltf_node*> breakables;
};

// Frames are the root (role root), every node below it apart from effect,
// corona, collision and breakable nodes, skinned meshes and mesh-only leaves
// below a joint (no skin, children or extras.gtasa), and the joints of the
// skin (format.md 5.3); a frame node's name without Blender's suffix is the
// frame name, at most 23 characters (5.4), and its full transform relative to
// its parent frame (scale, shear and mirroring included) is the frame matrix,
// as in a DFF. A mesh node that is neither a frame nor a data node is an
// atomic of its nearest frame ancestor, its transform relative to that frame
// baked into the geometry. The HAnim nodes are the joints of the skinned
// mesh's skin, else of the first skin, with their boneId (-1 when absent);
// the first joint's frame carries the node table, whose push and pop flags
// follow the joint tree, which the joint order must visit depth first.
bool PlanClump(const model::GltfDocument& document, ClumpPlan& plan, std::string& error);

}  // namespace cutscene
