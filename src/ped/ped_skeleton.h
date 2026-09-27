#pragma once

#include "model/clump_builder.h"
#include "model/gltf_document.h"
#include "model/transform.h"
#include "ped/ped_bones.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ped {

// A ped glb laid out as the frames, hierarchy and skin of a vanilla ped DFF.
struct SkeletonPlan {
    // The clump root first, then one frame per joint in the vanilla frame
    // order, named after its bone, with its HAnim data.
    std::vector<model::FrameSpec> frames;
    // The skinned mesh; its atomic hangs on atomicFrame, the frame of its
    // nearest joint ancestor (the clump root when it has none).
    const cgltf_node* meshNode = nullptr;
    int atomicFrame = 0;
    // Stock bone index of each skin joint, so JOINTS_0 values become the
    // bone indices of the stock hierarchy.
    std::vector<uint8_t> boneOfJoint;
    // Inverse bind matrices by stock bone index, GTA axes.
    std::array<model::Mat4, kStockBoneCount> inverseBinds;
};

// Finds the root by role and the skinned mesh, checks that the skin's joints
// carry exactly the 32 stock bone IDs (format.md 6.1) and that the stock
// order is a depth-first order of their tree, then plans the frames.
// Joints whose parent differs from 6.1 are logged.
bool PlanSkeleton(const model::GltfDocument& document, const std::string& modelName,
                  SkeletonPlan& plan, std::string& error);

}  // namespace ped
