#include "cutscene/clump_plan.h"

#include "model/extras.h"
#include "ped/skin_stream.h"

#include <algorithm>
#include <map>

namespace cutscene {
namespace {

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

bool InSubtree(const cgltf_node* node, const cgltf_node* root) {
    for (const cgltf_node* current = node; current; current = current->parent) {
        if (current == root) {
            return true;
        }
    }
    return false;
}

// The skinned meshes' skin, else the first skin: its joints are the HAnim
// nodes. nullptr for a clump without a hierarchy.
const cgltf_skin* HierarchySkin(const cgltf_data& data, std::string& error) {
    const cgltf_skin* skin = nullptr;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node& node = data.nodes[i];
        if (node.mesh && node.skin) {
            if (skin && skin != node.skin) {
                error = "skinned meshes use different skins";
                return nullptr;
            }
            skin = node.skin;
        }
    }
    return skin || data.skins_count == 0 ? skin : &data.skins[0];
}

bool IsJoint(const cgltf_skin* skin, const cgltf_node* node) {
    return skin && std::find(skin->joints, skin->joints + skin->joints_count, node) !=
                       skin->joints + skin->joints_count;
}

class Planner {
public:
    Planner(const model::GltfDocument& document, ClumpPlan& plan)
        : document_(document), data_(document.data()), plan_(plan) {}

    bool Plan(std::string& error) {
        root_ = FindRoot(document_, error);
        if (!root_) {
            return false;
        }
        plan_.skin = HierarchySkin(data_, error);
        if (!error.empty() || !CollectFrames(error) || !CheckJoints(error)) {
            return false;
        }
        if (plan_.skin && plan_.skin->joints_count > 0) {
            const model::NodeExtras& first = document_.Node(plan_.skin->joints[0]);
            if (!ped::CheckHAnimHeader({first.hierarchyFlags, first.keyFrameSize}, error)) {
                return false;
            }
        }
        toRoot_ = model::InverseAffine(document_.World(root_));
        AddFrames();
        PlaceAtomics();
        ReadInverseBinds();
        return true;
    }

private:
    // A mesh node without skin, children or GTA data below a joint: the shape
    // Blender gives a mesh parented to a bone. Its mesh is an atomic of the
    // joint's frame (format.md 5.3).
    bool IsBoneMesh(const cgltf_node* node, const model::NodeExtras& extras) const {
        return node->mesh && !node->skin && node->children_count == 0 && !extras.present &&
               node->parent && IsJoint(plan_.skin, node->parent);
    }

    // Effect, corona and collision nodes, and breakable fragments, which the
    // game reads only on single-atomic objects (format.md 9.2).
    static bool IsData(const model::NodeExtras& extras) {
        return extras.effect || extras.corona || extras.collision || extras.role == "breakable";
    }

    // Every node of the root's subtree is a frame except data nodes, skinned
    // meshes and bone meshes (format.md 5.3); joints are frames wherever they
    // are.
    bool IsFrameNode(const cgltf_node* node) const {
        const model::NodeExtras& extras = document_.Node(node);
        if (node == root_ || IsJoint(plan_.skin, node)) {
            return true;
        }
        return InSubtree(node, root_) && !IsData(extras) && !node->skin &&
               !IsBoneMesh(node, extras);
    }

    bool CollectFrames(std::string& error) {
        for (cgltf_size i = 0; i < data_.nodes_count; ++i) {
            const cgltf_node* node = &data_.nodes[i];
            if (!IsFrameNode(node)) {
                continue;
            }
            if (!InSubtree(node, root_)) {
                error = std::string("frame node ") + (node->name ? node->name : "") +
                        " is outside the root's subtree";
                return false;
            }
            if (node != root_ && node->name &&
                !model::CheckFrameName(model::StripBlenderSuffix(node->name), error)) {
                return false;
            }
            candidates_.push_back(node);
        }
        return true;
    }

    // The nearest frame ancestor among `set`, or nullptr.
    static const cgltf_node* Ancestor(const cgltf_node* node,
                                      const std::vector<const cgltf_node*>& set) {
        for (const cgltf_node* parent = node->parent; parent; parent = parent->parent) {
            if (std::find(set.begin(), set.end(), parent) != set.end()) {
                return parent;
            }
        }
        return nullptr;
    }

    // Push when a later joint shares the parent joint, pop when no joint
    // hangs below; the order must visit the joint tree depth first.
    bool CheckJoints(std::string& error) {
        if (!plan_.skin) {
            return true;
        }
        const std::vector<const cgltf_node*> joints(plan_.skin->joints,
                                                    plan_.skin->joints +
                                                        plan_.skin->joints_count);
        std::vector<int> parents;
        for (const cgltf_node* joint : joints) {
            const cgltf_node* parent = Ancestor(joint, joints);
            parents.push_back(parent ? static_cast<int>(std::find(joints.begin(), joints.end(),
                                                                  parent) -
                                                        joints.begin())
                                     : -1);
        }
        std::vector<int> path;
        for (size_t j = 0; j < joints.size(); ++j) {
            while (!path.empty() && path.back() != parents[j]) {
                path.pop_back();
            }
            if (parents[j] >= 0 && path.empty()) {
                error = "the skin's joint order does not visit the joint tree depth first at "
                        "joint " + std::to_string(j);
                return false;
            }
            path.push_back(static_cast<int>(j));
            uint32_t flags = 0;
            for (size_t later = j + 1; later < joints.size(); ++later) {
                flags |= parents[later] == parents[j] ? ped::kHAnimPush : 0;
            }
            const bool leaf = std::find(parents.begin(), parents.end(), static_cast<int>(j)) ==
                              parents.end();
            flags |= leaf ? ped::kHAnimPop : 0;
            nodes_.push_back({document_.Node(joints[j]).boneId, flags});
        }
        return true;
    }

    // Relative to the root, GTA axes; the root's own transform is ignored.
    model::Mat4 Relative(const cgltf_node* node) const {
        return node == root_ ? model::Identity()
                             : model::GltfToGta(model::Multiply(toRoot_, document_.World(node)));
    }

    // Frames in node order, each moved after its parent.
    std::vector<const cgltf_node*> CreationOrder() const {
        std::vector<const cgltf_node*> order;
        while (order.size() < candidates_.size()) {
            const size_t before = order.size();
            for (const cgltf_node* node : candidates_) {
                const cgltf_node* parent = node == root_ ? nullptr : Ancestor(node, candidates_);
                const bool placed = std::find(order.begin(), order.end(), node) != order.end();
                const bool ready =
                    !parent || std::find(order.begin(), order.end(), parent) != order.end();
                if (!placed && ready) {
                    order.push_back(node);
                }
            }
            if (order.size() == before) {
                break;
            }
        }
        return order;
    }

    void AddFrames() {
        for (const cgltf_node* node : CreationOrder()) {
            const cgltf_node* parent = node == root_ ? nullptr : Ancestor(node, candidates_);
            const int parentFrame = parent ? frameOf_.at(parent) : -1;
            const model::Mat4 local =
                parent ? model::Multiply(model::InverseAffine(Relative(parent)), Relative(node))
                       : model::Identity();
            const bool named = node != root_ && node->name;
            const std::string name = named ? model::StripBlenderSuffix(node->name) : std::string();
            model::FrameSpec frame{name, parentFrame, local};
            const model::NodeExtras& extras = document_.Node(node);
            if (IsJoint(plan_.skin, node)) {
                const size_t joint = static_cast<size_t>(
                    std::find(plan_.skin->joints, plan_.skin->joints + plan_.skin->joints_count,
                              node) -
                    plan_.skin->joints);
                frame.hanim = ped::HAnimStream(
                    extras.boneId, joint == 0 ? nodes_ : std::vector<ped::HAnimNode>(),
                    {extras.hierarchyFlags, extras.keyFrameSize});
            } else if (node != root_ && extras.boneId >= 0) {
                frame.hanim = ped::HAnimStream(extras.boneId, {}, {});
            }
            frameOf_[node] = static_cast<int>(plan_.frames.size());
            plan_.frames.push_back(std::move(frame));
        }
    }

    void PlaceAtomics() {
        for (cgltf_size i = 0; i < data_.nodes_count; ++i) {
            const cgltf_node* node = &data_.nodes[i];
            const model::NodeExtras& extras = document_.Node(node);
            const bool frame = frameOf_.count(node) != 0;
            if (!frame && InSubtree(node, root_) && extras.role == "breakable") {
                plan_.breakables.push_back(node);
            }
            if (!node->mesh || (!node->skin && !InSubtree(node, root_)) ||
                (!frame && IsData(extras))) {
                continue;
            }
            if (!frame && IsBoneMesh(node, extras)) {
                plan_.boneMeshes.push_back(node);
            }
            const cgltf_node* owner = frame ? node : Ancestor(node, candidates_);
            AtomicPlan atomic;
            atomic.node = node;
            atomic.frame = owner ? frameOf_.at(owner) : 0;
            atomic.skinned = node->skin != nullptr;
            if (!atomic.skinned) {
                const model::Mat4 frameWorld = owner ? Relative(owner) : model::Identity();
                atomic.bake = model::BakeInto(frameWorld, Relative(node));
            }
            plan_.atomics.push_back(atomic);
        }
    }

    void ReadInverseBinds() {
        const cgltf_skin* skin = plan_.skin;
        bool skinned = false;
        for (const AtomicPlan& atomic : plan_.atomics) {
            skinned = skinned || atomic.skinned;
        }
        for (cgltf_size j = 0; skinned && j < skin->joints_count; ++j) {
            model::Mat4 matrix = model::Identity();
            if (skin->inverse_bind_matrices) {
                cgltf_accessor_read_float(skin->inverse_bind_matrices, j, matrix.m, 16);
            }
            plan_.inverseBinds.push_back(model::GltfToGta(matrix));
            plan_.inverseBindWords.push_back(document_.Node(skin->joints[j]).inverseBindWords);
        }
    }

    const model::GltfDocument& document_;
    const cgltf_data& data_;
    ClumpPlan& plan_;
    const cgltf_node* root_ = nullptr;
    model::Mat4 toRoot_ = model::Identity();
    std::vector<const cgltf_node*> candidates_;
    std::vector<ped::HAnimNode> nodes_;
    std::map<const cgltf_node*, int> frameOf_;
};

}  // namespace

bool PlanClump(const model::GltfDocument& document, ClumpPlan& plan, std::string& error) {
    Planner planner(document, plan);
    return planner.Plan(error);
}

}  // namespace cutscene
