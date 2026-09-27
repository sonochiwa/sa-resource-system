#include "ped/ped_skeleton.h"

#include "core/log.h"
#include "ped/skin_stream.h"

#include <algorithm>

namespace ped {
namespace {

// The glb's joints by stock bone index, their parents and the root.
struct Joints {
    const cgltf_node* root = nullptr;
    std::array<const cgltf_node*, kStockBoneCount> nodes{};
    // Stock index of each joint's nearest joint ancestor, -1 for the root.
    std::array<int, kStockBoneCount> parents{};
};

const cgltf_node* FindRoot(const model::GltfDocument& document, std::string& error) {
    const cgltf_data& data = document.data();
    const cgltf_node* root = nullptr;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        if (document.Node(&data.nodes[i]).role == "root") {
            if (root) {
                error = "more than one node has role root";
                return nullptr;
            }
            root = &data.nodes[i];
        }
    }
    if (!root) {
        error = "no node has role root";
    }
    return root;
}

// The ped glb holds one skinned mesh (format.md 6.1).
const cgltf_node* FindSkinnedMesh(const cgltf_data& data, std::string& error) {
    const cgltf_node* found = nullptr;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        if (data.nodes[i].mesh && data.nodes[i].skin) {
            if (found) {
                error = "more than one skinned mesh; merging them is not supported";
                return nullptr;
            }
            found = &data.nodes[i];
        }
    }
    if (!found) {
        error = "no skinned mesh";
    }
    return found;
}

// Nearest ancestor of a node among the frames: a joint (its stock index) or
// the root (-1); -1 as well for a node outside the root's subtree.
int FrameAncestor(const cgltf_node* node, const Joints& joints) {
    for (const cgltf_node* parent = node->parent; parent; parent = parent->parent) {
        const auto found = std::find(joints.nodes.begin(), joints.nodes.end(), parent);
        if (found != joints.nodes.end()) {
            return static_cast<int>(found - joints.nodes.begin());
        }
        if (parent == joints.root) {
            return -1;
        }
    }
    return -1;
}

bool ReadJoints(const model::GltfDocument& document, const cgltf_skin& skin, Joints& joints,
                std::vector<uint8_t>& boneOfJoint, std::string& error) {
    if (skin.joints_count != kStockBoneCount) {
        error = "the skin has " + std::to_string(skin.joints_count) + " joints, not the stock 32";
        return false;
    }
    for (cgltf_size j = 0; j < skin.joints_count; ++j) {
        const int bone = StockBoneIndex(document.Node(skin.joints[j]).boneId);
        if (bone < 0 || joints.nodes[static_cast<size_t>(bone)]) {
            error = "joint " + std::string(skin.joints[j]->name ? skin.joints[j]->name : "") +
                    " has no stock boneId or repeats one";
            return false;
        }
        joints.nodes[static_cast<size_t>(bone)] = skin.joints[j];
        boneOfJoint.push_back(static_cast<uint8_t>(bone));
    }
    for (size_t bone = 0; bone < kStockBoneCount; ++bone) {
        joints.parents[bone] = FrameAncestor(joints.nodes[bone], joints);
    }
    return true;
}

// The stock order must visit the joint tree depth first, or the push and pop
// flags of the hierarchy cannot describe it.
bool CheckDepthFirst(const Joints& joints, const std::string& modelName, std::string& error) {
    std::vector<int> path;
    for (size_t bone = 0; bone < kStockBoneCount; ++bone) {
        const int parent = joints.parents[bone];
        if (parent != StockBoneIndex(kStockBones[bone].parentBoneId)) {
            core::Log("%s: joint %d hangs below bone %d instead of %d (format.md 6.1)",
                      modelName.c_str(), kStockBones[bone].boneId,
                      parent < 0 ? -1 : kStockBones[static_cast<size_t>(parent)].boneId,
                      kStockBones[bone].parentBoneId);
        }
        while (!path.empty() && path.back() != parent) {
            path.pop_back();
        }
        if (parent >= 0 && path.empty()) {
            error = "the stock bone order does not visit the joint tree depth first at bone " +
                    std::to_string(kStockBones[bone].boneId);
            return false;
        }
        path.push_back(static_cast<int>(bone));
    }
    return true;
}

// Push when a later bone shares the parent, pop when no bone hangs below.
std::vector<HAnimNode> HierarchyNodes(const Joints& joints) {
    std::vector<HAnimNode> nodes;
    for (size_t bone = 0; bone < kStockBoneCount; ++bone) {
        uint32_t flags = 0;
        for (size_t later = bone + 1; later < kStockBoneCount; ++later) {
            flags |= joints.parents[later] == joints.parents[bone] ? kHAnimPush : 0;
        }
        const bool leaf = std::find(joints.parents.begin(), joints.parents.end(),
                                    static_cast<int>(bone)) == joints.parents.end();
        nodes.push_back({kStockBones[bone].boneId, flags | (leaf ? kHAnimPop : 0)});
    }
    return nodes;
}

// Frames in the vanilla frame order, each after its parent.
std::vector<size_t> CreationOrder(const Joints& joints) {
    std::vector<size_t> order;
    while (order.size() < kStockBoneCount) {
        for (const int32_t boneId : kStockFrameOrder) {
            const size_t bone = static_cast<size_t>(StockBoneIndex(boneId));
            const int parent = joints.parents[bone];
            const bool placed = std::find(order.begin(), order.end(), bone) != order.end();
            const bool parentPlaced =
                parent < 0 || std::find(order.begin(), order.end(),
                                        static_cast<size_t>(parent)) != order.end();
            if (!placed && parentPlaced) {
                order.push_back(bone);
            }
        }
    }
    return order;
}

void AddFrames(const model::GltfDocument& document, const Joints& joints, SkeletonPlan& plan) {
    const model::Mat4 toRoot = model::InverseAffine(document.World(joints.root));
    const auto relative = [&](int bone) {
        return bone < 0 ? model::Identity()
                        : model::Multiply(toRoot,
                                          document.World(joints.nodes[static_cast<size_t>(bone)]));
    };
    const std::vector<HAnimNode> hierarchy = HierarchyNodes(joints);
    std::array<int, kStockBoneCount> frameOfBone{};
    plan.frames.push_back(model::FrameSpec{"", -1, model::Identity()});
    for (const size_t bone : CreationOrder(joints)) {
        const int parent = joints.parents[bone];
        const model::Mat4 local = model::Multiply(model::InverseAffine(relative(parent)),
                                                  relative(static_cast<int>(bone)));
        model::FrameSpec frame{kStockBones[bone].name,
                               parent < 0 ? 0 : frameOfBone[static_cast<size_t>(parent)],
                               model::RigidPart(model::GltfToGta(local))};
        frame.hanim = HAnimStream(kStockBones[bone].boneId,
                                  bone == 0 ? hierarchy : std::vector<HAnimNode>());
        frameOfBone[bone] = static_cast<int>(plan.frames.size());
        plan.frames.push_back(std::move(frame));
    }
    const int meshBone = FrameAncestor(plan.meshNode, joints);
    plan.atomicFrame = meshBone < 0 ? 0 : frameOfBone[static_cast<size_t>(meshBone)];
}

void ReadInverseBinds(const cgltf_skin& skin, SkeletonPlan& plan) {
    for (cgltf_size j = 0; j < skin.joints_count; ++j) {
        model::Mat4 matrix = model::Identity();
        if (skin.inverse_bind_matrices) {
            cgltf_accessor_read_float(skin.inverse_bind_matrices, j, matrix.m, 16);
        }
        plan.inverseBinds[plan.boneOfJoint[j]] = model::GltfToGta(matrix);
    }
}

}  // namespace

bool PlanSkeleton(const model::GltfDocument& document, const std::string& modelName,
                  SkeletonPlan& plan, std::string& error) {
    Joints joints;
    joints.root = FindRoot(document, error);
    plan.meshNode = joints.root ? FindSkinnedMesh(document.data(), error) : nullptr;
    if (!plan.meshNode ||
        !ReadJoints(document, *plan.meshNode->skin, joints, plan.boneOfJoint, error) ||
        !CheckDepthFirst(joints, modelName, error)) {
        return false;
    }
    AddFrames(document, joints, plan);
    ReadInverseBinds(*plan.meshNode->skin, plan);
    return true;
}

}  // namespace ped
