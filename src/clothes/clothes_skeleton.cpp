#include "clothes/clothes_plan.h"

#include "model/extras.h"

#include <algorithm>
#include <set>

namespace clothes {
namespace {

const cgltf_node* FindRoot(const model::GltfDocument& document, std::string& error) {
    const cgltf_data& data = document.data();
    const cgltf_node* root = nullptr;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        if (document.Node(&data.nodes[i]).role != "root") {
            continue;
        }
        if (root) {
            error = "more than one node has role root";
            return nullptr;
        }
        root = &data.nodes[i];
    }
    if (!root) {
        error = "no node has role root";
    }
    return root;
}

// Skin index of each joint's nearest joint ancestor, -1 for none.
std::vector<int> JointParents(const cgltf_skin& skin) {
    std::vector<int> parents(skin.joints_count, -1);
    for (cgltf_size j = 0; j < skin.joints_count; ++j) {
        for (const cgltf_node* node = skin.joints[j]->parent; node && parents[j] < 0;
             node = node->parent) {
            for (cgltf_size k = 0; k < skin.joints_count; ++k) {
                parents[j] = skin.joints[k] == node ? static_cast<int>(k) : parents[j];
            }
        }
    }
    return parents;
}

// Depth-first from the single root, siblings in skin order.
bool DepthFirstOrder(const std::vector<int>& parents, std::vector<size_t>& order,
                     std::string& error) {
    const auto roots = std::count(parents.begin(), parents.end(), -1);
    if (roots != 1) {
        error = "the skin's joints form " + std::to_string(roots) + " trees; clothes need one";
        return false;
    }
    std::vector<int> stack = {static_cast<int>(std::find(parents.begin(), parents.end(), -1) -
                                               parents.begin())};
    while (!stack.empty()) {
        const int joint = stack.back();
        stack.pop_back();
        order.push_back(static_cast<size_t>(joint));
        for (size_t child = parents.size(); child-- > 0;) {
            if (parents[child] == joint) {
                stack.push_back(static_cast<int>(child));
            }
        }
    }
    return true;
}

}  // namespace

bool PlanSkeleton(const model::GltfDocument& document, const cgltf_skin& skin,
                  ClothesSkeleton& skeleton, std::string& error) {
    const cgltf_node* root = FindRoot(document, error);
    if (!root) {
        return false;
    }
    if (skin.joints_count == 0 || skin.joints_count > kMaxNodes) {
        error = "the skin has " + std::to_string(skin.joints_count) + " joints; clothes have 1-" +
                std::to_string(kMaxNodes);
        return false;
    }
    std::set<int32_t> ids;
    for (cgltf_size j = 0; j < skin.joints_count; ++j) {
        const int32_t boneId = document.Node(skin.joints[j]).boneId;
        if (boneId < 0 || !ids.insert(boneId).second) {
            error = "joint " + std::string(skin.joints[j]->name ? skin.joints[j]->name : "") +
                    " has no boneId or repeats one";
            return false;
        }
    }
    const std::vector<int> parents = JointParents(skin);
    std::vector<size_t> order;
    if (!DepthFirstOrder(parents, order, error)) {
        return false;
    }
    std::vector<int> nodeOfJoint(skin.joints_count, -1);
    for (size_t node = 0; node < order.size(); ++node) {
        nodeOfJoint[order[node]] = static_cast<int>(node);
    }
    const model::Mat4 toRoot = model::InverseAffine(document.World(root));
    std::vector<model::Mat4> worlds;
    for (const size_t joint : order) {
        const cgltf_node* node = skin.joints[joint];
        worlds.push_back(model::GltfToGta(model::Multiply(toRoot, document.World(node))));
        ClothesJoint spec;
        spec.name = model::StripBlenderSuffix(node->name ? node->name : "");
        spec.boneId = document.Node(node).boneId;
        spec.parent = parents[joint] < 0 ? -1 : nodeOfJoint[static_cast<size_t>(parents[joint])];
        const model::Mat4 parentWorld =
            spec.parent < 0 ? model::Identity() : worlds[static_cast<size_t>(spec.parent)];
        spec.local = model::RigidFrame(
            node, model::Multiply(model::InverseAffine(parentWorld), worlds.back()),
            model::RigidReason::kJoint, skeleton.rigid);
        skeleton.nodes.push_back(std::move(spec));
        skeleton.jointNodes.push_back(node);
        model::Mat4 inverse = model::Identity();
        if (skin.inverse_bind_matrices) {
            cgltf_accessor_read_float(skin.inverse_bind_matrices, joint, inverse.m, 16);
        }
        skeleton.inverseBinds.push_back(model::GltfToGta(inverse));
    }
    skeleton.bindChange = model::Multiply(worlds.front(), skeleton.inverseBinds.front());
    skeleton.rebind = !model::NearlyEqual(skeleton.bindChange, model::Identity());
    return true;
}

}  // namespace clothes
