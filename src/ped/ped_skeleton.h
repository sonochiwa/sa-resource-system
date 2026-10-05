#pragma once

#include "model/clump_builder.h"
#include "model/gltf_document.h"
#include "model/rigid_frames.h"
#include "model/transform.h"
#include "ped/ped_bones.h"
#include "ped/skin_stream.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ped {

// A ped glb laid out as the frames, hierarchy and skin of a vanilla ped DFF.
struct SkeletonPlan {
    // The clump root first, then one frame per joint, depth first in the
    // glb's child order, named after its bone, with its HAnim data.
    std::vector<model::FrameSpec> frames;
    // The skinned mesh; its atomic hangs on atomicFrame, the frame of its
    // nearest joint ancestor (the clump root when it has none).
    const cgltf_node* meshNode = nullptr;
    int atomicFrame = 0;
    // Hierarchy node of each skin joint, so JOINTS_0 values become the bone
    // indices of the hierarchy.
    std::vector<uint8_t> boneOfJoint;
    // Inverse bind matrices by hierarchy node, GTA axes, and their flag and
    // pad words from the joints' extras.
    std::array<model::Mat4, kStockBoneCount> inverseBinds;
    std::array<MatrixWords, kStockBoneCount> inverseBindWords{};
    // Joints whose scale or shear the frames drop (format.md 5.2).
    std::vector<model::RigidNode> rigid;
};

// The HAnim nodes of a joint tree, given the parent of each stock bone (index
// in kStockBones, -1 below the clump root). The engine walks the nodes in
// order with a matrix stack, so the order is depth first: each bone's
// children in stock order, which is the stock order for the stock tree and
// vanilla hern's order for its swapped spine bones. The flags are the ones
// every vanilla ped DFF stores: push when a later node shares the parent, pop
// when no node hangs below. False when more than one joint hangs below the
// clump root: the engine's bone position table skips the first node's flags.
bool HierarchyOfTree(const std::array<int, kStockBoneCount>& parents,
                     std::vector<HAnimNode>& nodes, std::string& error);

// Finds the root by role and the skinned mesh, checks that the skin's joints
// carry exactly the 32 stock bone IDs (format.md 6.1), orders them as
// HierarchyOfTree does and plans the frames. Joints whose parent differs from
// 6.1 are logged.
bool PlanSkeleton(const model::GltfDocument& document, const std::string& modelName,
                  SkeletonPlan& plan, std::string& error);

}  // namespace ped
