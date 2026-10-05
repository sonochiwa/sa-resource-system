#include "object/object_tree.h"

#include "core/log.h"

#include <algorithm>

namespace object {
namespace {

struct WeaponRole {
    const char* role;
    const char* side;
    const char* frame;
};

// Frames the engine finds by name on weapon clumps (format.md 9.1).
constexpr WeaponRole kWeaponRoles[] = {
    {"muzzleFlash", "", "gunflash"},
    {"spinningBarrel", "", "minigun2"},
    {"jetpackNozzle", "left", "jetball1"},
    {"jetpackNozzle", "right", "jetball2"},
};

class Walker {
public:
    Walker(const model::GltfDocument& document, ModelKind kind, const std::string& modelName,
           ObjectTree& tree)
        : document_(document), kind_(kind), modelName_(modelName), tree_(tree) {}

    // False, with the reason, when a frame name does not fit the engine's
    // name field (format.md 5.4).
    bool Walk(const cgltf_node* root, std::string& error) {
        root_ = root;
        Visit(root, true, 0, -1);
        error = error_;
        return error_.empty();
    }

private:
    model::Mat4 World(const cgltf_node* node) const {
        return document_.Relative(root_, node);
    }

    bool IsData(const cgltf_node* node, const model::NodeExtras& extras, int owner) {
        // Collision nodes are compiled by collision::BuildModel.
        if (extras.collision) {
            return true;
        }
        if (extras.effect || extras.corona) {
            tree_.effects.push_back({node, World(node), owner});
            return true;
        }
        if (extras.role == "breakable") {
            tree_.breakables.push_back({node, World(node), owner});
            return true;
        }
        return false;
    }

    std::string FrameName(const cgltf_node* node, const model::NodeExtras& extras, bool root) {
        if (kind_ == ModelKind::kWeapon) {
            if (root) {
                return modelName_;
            }
            for (const WeaponRole& role : kWeaponRoles) {
                if (extras.role == role.role && extras.side == role.side) {
                    return role.frame;
                }
            }
            if (!extras.role.empty() && extras.role != "root") {
                core::Log("%s: weapon role %s %s has no frame; node name kept",
                          modelName_.c_str(), extras.role.c_str(), extras.side.c_str());
            }
        }
        const std::string name = model::StripBlenderSuffix(node->name ? node->name : "");
        std::string error;
        if (error_.empty() && !model::CheckFrameName(name, error)) {
            error_ = error;
        }
        return name;
    }

    void Visit(const cgltf_node* node, bool root, int owner, int parentFrame) {
        const model::NodeExtras& extras = document_.Node(node);
        if (!root && IsData(node, extras, owner)) {
            return;
        }
        int frame = parentFrame;
        if (kind_ == ModelKind::kAtomic) {
            // The nearest node that sets state decides (format.md 5.3), so an
            // ok node below a damaged one belongs to the model's atomic again.
            if (extras.state == "damaged") {
                owner = 1;
            } else if (extras.state == "ok") {
                owner = 0;
            }
            if (node->mesh) {
                tree_.meshes.push_back({node, World(node), owner});
            }
        } else {
            frame = static_cast<int>(tree_.frames.size());
            tree_.frames.push_back(
                {node, FrameName(node, extras, root), root ? -1 : parentFrame, World(node)});
            if (node->mesh) {
                tree_.meshes.push_back({node, World(node), frame});
            }
        }
        for (cgltf_size i = 0; i < node->children_count; ++i) {
            Visit(node->children[i], false, owner, frame);
        }
    }

    const model::GltfDocument& document_;
    ModelKind kind_;
    const std::string& modelName_;
    ObjectTree& tree_;
    const cgltf_node* root_ = nullptr;
    std::string error_;
};

}  // namespace

bool BuildObjectTree(const model::GltfDocument& document, ModelKind kind,
                     const std::string& modelName, ObjectTree& tree, std::string& error) {
    const cgltf_data& data = document.data();
    const cgltf_node* root = nullptr;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        if (document.Node(&data.nodes[i]).role != "root") {
            continue;
        }
        if (root) {
            error = "more than one node has role root";
            return false;
        }
        root = &data.nodes[i];
    }
    if (!root) {
        error = "no node has role root";
        return false;
    }
    if (document.Node(root).formatVersion != 1) {
        error = "the root node has no formatVersion 1";
        return false;
    }
    if (!Walker(document, kind, modelName, tree).Walk(root, error)) {
        return false;
    }
    // Atomics go into the clump in the order of their mesh nodes in the nodes
    // array (format.md 5.3).
    std::stable_sort(tree.meshes.begin(), tree.meshes.end(),
                     [&](const MeshNode& a, const MeshNode& b) {
                         return cgltf_node_index(&document.data(), a.node) <
                                cgltf_node_index(&document.data(), b.node);
                     });
    return true;
}

std::vector<model::Mat4> PlanClumpFrames(const model::GltfDocument& document,
                                         const ObjectTree& tree, bool animated,
                                         std::vector<model::FrameSpec>& frames,
                                         std::vector<model::RigidNode>& rigid) {
    std::vector<model::Mat4> worlds;
    for (const FrameNode& frame : tree.frames) {
        model::Mat4 world = model::Identity();
        if (frame.parent >= 0) {
            world = animated ? model::RigidFrame(frame.node, frame.world,
                                                 model::RigidReason::kAnimatedObject, rigid)
                             : frame.world;
        }
        const size_t parent = static_cast<size_t>(frame.parent);
        const model::Mat4 local =
            frame.parent < 0 ? model::Identity()
                             : document.Between(tree.frames.front().node, tree.frames[parent].node,
                                                worlds[parent], frame.node, world);
        frames.push_back({frame.name, frame.parent, local});
        worlds.push_back(world);
    }
    return worlds;
}

}  // namespace object
