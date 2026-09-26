#include "vehicle/vehicle_tree.h"

#include "core/log.h"
#include "vehicle/frame_names.h"

#include <set>

namespace vehicle {
namespace {

constexpr int kMaxDepth = 64;
constexpr int kFormatVersion = 1;

NodeKind KindOf(const model::NodeExtras& extras) {
    if (extras.role.empty()) {
        return NodeKind::kRoleless;
    }
    if (extras.role == "dummy") {
        return NodeKind::kDummy;
    }
    if (extras.role == "upgradeMount") {
        return NodeKind::kMount;
    }
    return extras.role == "extra" ? NodeKind::kExtra : NodeKind::kPart;
}

class Walker {
public:
    Walker(const model::GltfDocument& document, VehicleClass vehicleClass, VehicleTree& tree)
        : document_(document), class_(vehicleClass), tree_(tree) {}

    bool Run(std::string& error) {
        const cgltf_node* root = FindRoot(error);
        if (!root) {
            return false;
        }
        toRoot_ = model::InverseAffine(document_.World(root));
        tree_.nodes.push_back({root, Index(root), -1, NodeKind::kRoot, -1, "", "",
                               model::Identity()});
        for (cgltf_size i = 0; i < root->children_count; ++i) {
            if (!Visit(root->children[i], 0, 1, error)) {
                return false;
            }
        }
        if (root->mesh) {
            core::Log("the root node's mesh is ignored");
        }
        return ChoosePivots(error);
    }

private:
    size_t Index(const cgltf_node* node) const {
        return cgltf_node_index(&document_.data(), node);
    }

    const cgltf_node* FindRoot(std::string& error) const {
        const cgltf_data& data = document_.data();
        const cgltf_node* root = nullptr;
        for (cgltf_size i = 0; i < data.nodes_count; ++i) {
            if (document_.Node(&data.nodes[i]).role != "root") {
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
        } else if (document_.Node(root).formatVersion != kFormatVersion) {
            error = "the root node's formatVersion is not 1";
            root = nullptr;
        }
        return root;
    }

    // Collision, corona and effect nodes are data: never frames.
    bool ConsumeData(const cgltf_node* node, const model::NodeExtras& extras) {
        const model::Mat4 world = model::GltfToGta(model::Multiply(toRoot_, document_.World(node)));
        if (extras.collision) {
            tree_.collision.push_back({node, world});
        } else if (extras.corona && node->light) {
            tree_.lights.push_back({node, world});
        } else if (extras.corona || extras.effect) {
            core::Log("node %s: 2dfx other than lights are not loaded yet",
                      node->name ? node->name : "");
        } else {
            return false;
        }
        return true;
    }

    bool Visit(const cgltf_node* node, int parent, int depth, std::string& error) {
        const model::NodeExtras& extras = document_.Node(node);
        if (depth > kMaxDepth || ConsumeData(node, extras)) {
            return true;
        }
        if (extras.role == "root") {
            error = "a root node below the root";
            return false;
        }
        const NodeKind kind = KindOf(extras);
        std::string frame;
        if (kind != NodeKind::kRoleless && !RoleFrameName(class_, extras, frame)) {
            error = "role " + extras.role + " " + extras.side + " " + std::to_string(extras.index) +
                    " " + extras.motion + extras.dummy + extras.upgradeSlot +
                    " is not in the class table";
            return false;
        }
        TreeNode entry = {node, Index(node), parent, kind, -1, extras.state, extras.lod,
                          model::GltfToGta(model::Multiply(toRoot_, document_.World(node)))};
        const TreeNode& above = tree_.nodes[static_cast<size_t>(parent)];
        entry.owner = kind != NodeKind::kRoleless ? static_cast<int>(tree_.nodes.size())
                                                   : above.owner;
        // State and lod are inherited up to and including the nearest role node.
        if (kind == NodeKind::kRoleless && above.kind != NodeKind::kRoot) {
            entry.state = entry.state.empty() ? above.state : entry.state;
            entry.lod = entry.lod.empty() ? above.lod : entry.lod;
        }
        tree_.nodes.push_back(std::move(entry));
        const int index = static_cast<int>(tree_.nodes.size() - 1);
        for (cgltf_size i = 0; i < node->children_count; ++i) {
            if (!Visit(node->children[i], index, depth + 1, error)) {
                return false;
            }
        }
        return true;
    }

    // The role node without state and lod carries the pivot, else the ok
    // one, else the first in node order.
    bool ChoosePivots(std::string& error) {
        std::set<std::string> seen;
        for (size_t i = 0; i < tree_.nodes.size(); ++i) {
            const TreeNode& node = tree_.nodes[i];
            if (node.kind == NodeKind::kRoleless || node.kind == NodeKind::kRoot) {
                continue;
            }
            const model::NodeExtras& extras = document_.Node(node.node);
            const bool damagedMount = node.kind == NodeKind::kMount && extras.state == "damaged";
            const std::string key = PartKey(extras) + "|" + extras.dummy + "|" +
                                    extras.upgradeSlot + (damagedMount ? "|d" : "");
            if (!seen.insert(key + "|" + extras.state + "|" + extras.lod).second) {
                error = "two role nodes " + key + " with the same state and lod";
                return false;
            }
            if (node.kind == NodeKind::kPart) {
                ChoosePivot(static_cast<int>(i), extras);
            }
        }
        return true;
    }

    void ChoosePivot(int node, const model::NodeExtras& extras) {
        const auto found = tree_.pivots.find(PartKey(extras));
        if (found == tree_.pivots.end()) {
            tree_.pivots[PartKey(extras)] = node;
            return;
        }
        const model::NodeExtras& current =
            document_.Node(tree_.nodes[static_cast<size_t>(found->second)].node);
        const bool plain = extras.state.empty() && extras.lod.empty();
        const bool currentPlain = current.state.empty() && current.lod.empty();
        if (!currentPlain && (plain || (current.state != "ok" && extras.state == "ok"))) {
            found->second = node;
        }
    }

    const model::GltfDocument& document_;
    VehicleClass class_;
    VehicleTree& tree_;
    model::Mat4 toRoot_ = model::Identity();
};

}  // namespace

bool BuildVehicleTree(const model::GltfDocument& document, VehicleClass vehicleClass,
                      VehicleTree& tree, std::string& error) {
    return Walker(document, vehicleClass, tree).Run(error);
}

std::string PartKey(const model::NodeExtras& extras) {
    return extras.role + "|" + extras.side + "|" + std::to_string(extras.index) + "|" +
           extras.motion;
}

}  // namespace vehicle
