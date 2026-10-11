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

// The first part supplies the shared skeleton (format.md 8.1).
const cgltf_node* FindSkinnedMesh(const cgltf_data& data, std::string& error) {
    const cgltf_node* found = nullptr;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        if (data.nodes[i].mesh && data.nodes[i].skin) {
            if (!found) {
                found = &data.nodes[i];
            }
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

// Reads the stock bone of every skin joint.
bool ReadJoints(const model::GltfDocument& document, const cgltf_skin& skin, Joints& joints,
                std::vector<int>& stockOfJoint, std::string& error) {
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
        stockOfJoint.push_back(bone);
    }
    for (size_t bone = 0; bone < kStockBoneCount; ++bone) {
        joints.parents[bone] = FrameAncestor(joints.nodes[bone], joints);
    }
    return true;
}

void LogStockParents(const Joints& joints, const std::string& modelName) {
    for (size_t bone = 0; bone < kStockBoneCount; ++bone) {
        const int parent = joints.parents[bone];
        if (parent != StockBoneIndex(kStockBones[bone].parentBoneId)) {
            core::Log("%s: joint %d hangs below bone %d instead of %d (format.md 8.1)",
                      modelName.c_str(), kStockBones[bone].boneId,
                      parent < 0 ? -1 : kStockBones[static_cast<size_t>(parent)].boneId,
                      kStockBones[bone].parentBoneId);
        }
    }
}

// Frames depth first in the glb's child order from the one joint below the
// clump root, whose subtree holds every other joint: RwFrameAddChild then
// gives the joints of a frame in the order its node lists them (format.md
// 5.3), as the DFF reader does with the frame list.
std::vector<size_t> CreationOrder(const Joints& joints) {
    std::vector<size_t> order;
    std::vector<const cgltf_node*> pending;
    for (size_t bone = 0; bone < kStockBoneCount; ++bone) {
        if (joints.parents[bone] < 0) {
            pending.push_back(joints.nodes[bone]);
        }
    }
    while (!pending.empty()) {
        const cgltf_node* node = pending.back();
        pending.pop_back();
        const auto found = std::find(joints.nodes.begin(), joints.nodes.end(), node);
        if (found != joints.nodes.end()) {
            order.push_back(static_cast<size_t>(found - joints.nodes.begin()));
        }
        for (cgltf_size i = node->children_count; i-- > 0;) {
            pending.push_back(node->children[i]);
        }
    }
    return order;
}

// The hierarchy sits on the frame of its first node.
void AddFrames(const model::GltfDocument& document, const Joints& joints,
               const std::vector<HAnimNode>& hierarchy, SkeletonPlan& plan) {
    std::array<int, kStockBoneCount> frameOfBone{};
    plan.frames.push_back(model::FrameSpec{"", -1, model::Identity()});
    for (const size_t bone : CreationOrder(joints)) {
        const int parent = joints.parents[bone];
        const model::Mat4 local = document.Relative(
            parent < 0 ? joints.root : joints.nodes[static_cast<size_t>(parent)],
            joints.nodes[bone]);
        model::FrameSpec frame{
            kStockBones[bone].name, parent < 0 ? 0 : frameOfBone[static_cast<size_t>(parent)],
            model::RigidFrame(joints.nodes[bone], local, model::RigidReason::kJoint, plan.rigid)};
        const int32_t boneId = kStockBones[bone].boneId;
        const model::NodeExtras& extras = document.Node(joints.nodes[bone]);
        frame.hanim = HAnimStream(
            boneId, boneId == hierarchy.front().boneId ? hierarchy : std::vector<HAnimNode>(),
            {extras.hierarchyFlags, extras.keyFrameSize});
        frameOfBone[bone] = static_cast<int>(plan.frames.size());
        plan.frames.push_back(std::move(frame));
    }
    const int meshBone = FrameAncestor(plan.meshNode, joints);
    plan.atomicFrame = meshBone < 0 ? 0 : frameOfBone[static_cast<size_t>(meshBone)];
}

// Renumbers the skin joints and their inverse bind matrices into node order.
void MapSkin(const model::GltfDocument& document, const cgltf_skin& skin,
             const std::vector<int>& stockOfJoint, const std::vector<HAnimNode>& hierarchy,
             SkeletonPlan& plan) {
    for (cgltf_size j = 0; j < skin.joints_count; ++j) {
        const int32_t boneId = kStockBones[static_cast<size_t>(stockOfJoint[j])].boneId;
        size_t node = 0;
        while (hierarchy[node].boneId != boneId) {
            ++node;
        }
        model::Mat4 matrix = model::Identity();
        if (skin.inverse_bind_matrices) {
            cgltf_accessor_read_float(skin.inverse_bind_matrices, j, matrix.m, 16);
        }
        plan.boneOfJoint.push_back(static_cast<uint8_t>(node));
        plan.inverseBinds[node] = model::GltfToGta(matrix);
        plan.inverseBindWords[node] = document.Node(skin.joints[j]).inverseBindWords;
    }
}

bool AddParts(const model::GltfDocument& document, const Joints& joints,
              SkeletonPlan& plan, std::string& error) {
    const cgltf_skin& first = *plan.meshNode->skin;
    const cgltf_data& data = document.data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        if (!node->mesh || !node->skin) {
            continue;
        }
        const auto reject = [&](const char* reason) {
            error = "mesh " + std::string(node->name ? node->name : "") + ": " + reason;
            return false;
        };
        if (node->skin->joints_count != first.joints_count ||
            FrameAncestor(node, joints) != FrameAncestor(plan.meshNode, joints)) {
            return reject("parts must share the 32 joint nodes and the same atomic frame");
        }
        std::vector<uint8_t> mapping;
        for (cgltf_size j = 0; j < node->skin->joints_count; ++j) {
            const auto found = std::find(first.joints, first.joints + first.joints_count,
                                         node->skin->joints[j]);
            if (found == first.joints + first.joints_count ||
                std::find(mapping.begin(), mapping.end(),
                          static_cast<uint8_t>(found - first.joints)) != mapping.end()) {
                return reject("parts must share the same joint nodes without duplicates");
            }
            const auto index = static_cast<uint8_t>(found - first.joints);
            model::Mat4 a = model::Identity();
            model::Mat4 b = model::Identity();
            if (first.inverse_bind_matrices) {
                cgltf_accessor_read_float(first.inverse_bind_matrices, index, a.m, 16);
            }
            if (node->skin->inverse_bind_matrices) {
                cgltf_accessor_read_float(node->skin->inverse_bind_matrices, j, b.m, 16);
            }
            if (!std::equal(std::begin(a.m), std::end(a.m), std::begin(b.m))) {
                return reject("parts must have the same inverse bind matrices by joint");
            }
            mapping.push_back(index);
        }
        const model::MeshExtras& a = document.Mesh(plan.meshNode->mesh);
        const model::MeshExtras& b = document.Mesh(node->mesh);
        if (a.normals != b.normals || a.lit != b.lit) {
            return reject("parts must have matching normals and lit settings");
        }
        plan.meshNodes.push_back(node);
        plan.jointMaps.push_back(std::move(mapping));
    }
    return true;
}

}  // namespace

bool HierarchyOfTree(const std::array<int, kStockBoneCount>& parents,
                     std::vector<HAnimNode>& nodes, std::string& error) {
    std::vector<int> pending;
    for (int bone = static_cast<int>(kStockBoneCount) - 1; bone >= 0; --bone) {
        if (parents[static_cast<size_t>(bone)] < 0) {
            pending.push_back(bone);
        }
    }
    if (pending.size() != 1) {
        error = std::to_string(pending.size()) +
                " joints hang below the clump root; the engine needs one joint above all others";
        return false;
    }
    std::vector<int> order;
    while (!pending.empty()) {
        const int bone = pending.back();
        pending.pop_back();
        order.push_back(bone);
        for (int child = static_cast<int>(kStockBoneCount) - 1; child >= 0; --child) {
            if (parents[static_cast<size_t>(child)] == bone) {
                pending.push_back(child);
            }
        }
    }
    nodes.clear();
    for (size_t i = 0; i < order.size(); ++i) {
        const int parent = parents[static_cast<size_t>(order[i])];
        uint32_t flags = 0;
        for (size_t later = i + 1; later < order.size(); ++later) {
            flags |= parents[static_cast<size_t>(order[later])] == parent ? kHAnimPush : 0;
        }
        const bool leaf = std::find(parents.begin(), parents.end(), order[i]) == parents.end();
        nodes.push_back({kStockBones[static_cast<size_t>(order[i])].boneId,
                         flags | (leaf ? kHAnimPop : 0)});
    }
    return true;
}

bool PlanSkeleton(const model::GltfDocument& document, const std::string& modelName,
                  SkeletonPlan& plan, std::string& error) {
    Joints joints;
    joints.root = FindRoot(document, error);
    plan.meshNode = joints.root ? FindSkinnedMesh(document.data(), error) : nullptr;
    std::vector<int> stockOfJoint;
    std::vector<HAnimNode> hierarchy;
    if (!plan.meshNode ||
        !ReadJoints(document, *plan.meshNode->skin, joints, stockOfJoint, error) ||
        !HierarchyOfTree(joints.parents, hierarchy, error)) {
        return false;
    }
    for (size_t bone = 0; bone < kStockBoneCount; ++bone) {
        const model::NodeExtras& extras = document.Node(joints.nodes[bone]);
        if (kStockBones[bone].boneId == hierarchy.front().boneId &&
            !CheckHAnimHeader({extras.hierarchyFlags, extras.keyFrameSize}, error)) {
            return false;
        }
    }
    LogStockParents(joints, modelName);
    AddFrames(document, joints, hierarchy, plan);
    MapSkin(document, *plan.meshNode->skin, stockOfJoint, hierarchy, plan);
    return AddParts(document, joints, plan, error);
}

bool BuildPedMesh(const model::GltfDocument& document, const SkeletonPlan& plan,
                  model::MeshData& mesh, std::string& error) {
    std::vector<int> used;
    for (size_t p = 0; p < plan.meshNodes.size(); ++p) {
        const cgltf_node* node = plan.meshNodes[p];
        const std::vector<uint8_t>& mapping = plan.jointMaps[p];
        model::MeshData part;
        std::vector<uint8_t> bones;
        for (uint8_t joint : mapping) {
            bones.push_back(plan.boneOfJoint[joint]);
        }
        std::vector<uint8_t> skin;
        if (!model::AppendMesh(document, node->mesh, model::Identity(), part, error) ||
            !SkinStream(part, bones, plan.inverseBinds, plan.inverseBindWords, skin, error)) {
            error = "mesh " + std::string(node->name ? node->name : "") + ": " + error;
            return false;
        }
        const size_t base = mesh.positions.size();
        if (!model::AppendMesh(document, node->mesh, model::Identity(), mesh, error)) {
            return false;
        }
        for (size_t v = base; v < mesh.joints.size(); ++v) {
            for (uint8_t& joint : mesh.joints[v]) {
                joint = mapping[joint];
            }
        }
        // SkinStream validated the explicit list, or computed it from weights.
        for (size_t b = 0; b < skin[1]; ++b) {
            const auto found = std::find(plan.boneOfJoint.begin(), plan.boneOfJoint.end(),
                                         skin[4 + b]);
            const int joint = static_cast<int>(found - plan.boneOfJoint.begin());
            if (std::find(used.begin(), used.end(), joint) == used.end()) {
                used.push_back(joint);
            }
        }
    }
    if (mesh.positions.size() > 65535) {
        error = "the combined ped mesh has more than 65535 vertices";
        return false;
    }
    mesh.usedJoints = std::move(used);
    return true;
}

}  // namespace ped
