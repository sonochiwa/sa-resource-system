#include "vehicle/hierarchy_plan.h"

#include "core/log.h"
#include "vehicle/frame_names.h"

#include <map>

namespace vehicle {
namespace {

// Chassis part ID in every class table that has one.
constexpr int kChassisId = 1;

class Planner {
public:
    Planner(const model::GltfDocument& document, const VehicleTree& tree, VehicleClass type,
            VehiclePlan& plan)
        : document_(document), tree_(tree), class_(type), plan_(plan),
          frameOf_(tree.nodes.size(), -1) {}

    bool Run(const std::string& modelName) {
        // Mounts and extras hang from part frames that may come later in node order.
        for (const bool late : {false, true}) {
            for (size_t i = 0; i < tree_.nodes.size(); ++i) {
                const NodeKind kind = tree_.nodes[i].kind;
                if ((kind == NodeKind::kMount || kind == NodeKind::kExtra) == late) {
                    EmitFrame(static_cast<int>(i), modelName);
                }
            }
        }
        // Member frames come last, so RwFrameAddChild puts them first among
        // their siblings, where the engine's main wheel search looks.
        for (size_t i = 0; i < tree_.nodes.size(); ++i) {
            if (tree_.nodes[i].node->mesh) {
                PlaceMesh(static_cast<int>(i));
            }
        }
        return true;
    }

private:
    const TreeNode& Node(int node) const { return tree_.nodes[static_cast<size_t>(node)]; }
    const model::NodeExtras& Extras(int node) const { return document_.Node(Node(node).node); }

    int PivotOf(int node) const {
        const int owner = Node(node).owner;
        return owner >= 0 && Node(owner).kind == NodeKind::kPart
                   ? tree_.pivots.at(PartKey(Extras(owner)))
                   : -1;
    }

    bool IsMember(int node) const {
        return Node(node).kind == NodeKind::kRoleless && Node(node).node->mesh &&
               PivotOf(node) >= 0;
    }

    bool IsFrameNode(int node) const {
        switch (Node(node).kind) {
        case NodeKind::kRoot:
        case NodeKind::kDummy:
        case NodeKind::kMount:
        case NodeKind::kExtra:
            return true;
        case NodeKind::kPart:
            return PivotOf(node) == node;
        case NodeKind::kRoleless:
            break;
        }
        // A mesh below a dummy, mount or extra belongs to it and makes no frame.
        return !IsMember(node) &&
               (Extras(node).present || (Node(node).node->mesh && Node(node).owner < 0));
    }

    // The frame a node's children hang from; members and the other role
    // nodes of a part stand for its pivot frame.
    int StandInFrame(int node) const {
        if (Node(node).kind == NodeKind::kPart || IsMember(node)) {
            return frameOf_[static_cast<size_t>(PivotOf(node))];
        }
        return IsFrameNode(node) ? frameOf_[static_cast<size_t>(node)] : -1;
    }

    int ParentFrame(int node) const {
        for (int a = Node(node).parent; a >= 0; a = Node(a).parent) {
            const NodeKind kind = Node(a).kind;
            if (kind == NodeKind::kDummy || kind == NodeKind::kMount || kind == NodeKind::kExtra) {
                continue;
            }
            const int frame = StandInFrame(a);
            if (frame >= 0) {
                return frame;
            }
        }
        return 0;
    }

    int ChassisFrame() const {
        for (const auto& [key, pivot] : tree_.pivots) {
            const PivotEntry* entry = FindPivot(class_, Extras(pivot));
            if (entry && entry->id == kChassisId) {
                return frameOf_[static_cast<size_t>(pivot)];
            }
        }
        return 0;
    }

    // Upgrade mounts need a parent with a component ID.
    int PartFrameWithId(int node) const {
        for (int a = Node(node).parent; a >= 0; a = Node(a).parent) {
            const PivotEntry* entry =
                Node(a).kind == NodeKind::kPart ? FindPivot(class_, Extras(a)) : nullptr;
            if (entry && entry->id > 0) {
                return StandInFrame(a);
            }
        }
        return ChassisFrame();
    }

    int AddFrame(const std::string& name, int parent, const model::Mat4& world) {
        const model::Mat4 parentWorld =
            parent < 0 ? model::Identity() : worlds_[static_cast<size_t>(parent)];
        plan_.frames.push_back(
            {name, parent, model::Multiply(model::InverseAffine(parentWorld), world)});
        worlds_.push_back(world);
        return static_cast<int>(plan_.frames.size() - 1);
    }

    // A role-less frame inside a part never takes the name of one of the
    // part's member frames (a meshless vanilla duplicate such as a second
    // bonnet_ok); it becomes node<N> instead.
    std::string RolelessName(int node) const {
        const TreeNode& source = Node(node);
        const bool alpha = Extras(node).renderPath == "alpha";
        const std::string name = RolelessFrameName(source.node->name, source.state, source.lod,
                                                   alpha, source.gltfIndex, class_);
        const int pivot = PivotOf(node);
        const PivotEntry* entry = pivot >= 0 ? FindPivot(class_, Extras(pivot)) : nullptr;
        if (entry && _stricmp(name.c_str(), MemberFrameName(*entry, source.state, source.lod,
                                                            alpha, Node(pivot).gltfIndex)
                                                .c_str()) == 0) {
            return "node" + std::to_string(source.gltfIndex) +
                   StateSuffix(source.state, source.lod);
        }
        return name;
    }

    void EmitFrame(int node, const std::string& modelName) {
        const TreeNode& source = Node(node);
        if (source.kind == NodeKind::kRoot) {
            frameOf_[static_cast<size_t>(node)] = AddFrame(modelName, -1, model::Identity());
            return;
        }
        if (!IsFrameNode(node)) {
            return;
        }
        std::string name;
        int parent = ParentFrame(node);
        if (source.kind == NodeKind::kRoleless) {
            name = RolelessName(node);
        } else {
            RoleFrameName(class_, Extras(node), name);
            if (source.kind == NodeKind::kMount) {
                parent = PartFrameWithId(node);
            } else if (source.kind == NodeKind::kExtra) {
                parent = ExtrasUnderRoot(class_) ? 0 : ChassisFrame();
            }
        }
        frameOf_[static_cast<size_t>(node)] =
            AddFrame(name, parent, model::RigidPart(source.world));
    }

    int MemberFrame(int node, int pivot) {
        const TreeNode& source = Node(node);
        const int pivotFrame = frameOf_[static_cast<size_t>(pivot)];
        const PivotEntry* entry = FindPivot(class_, Extras(pivot));
        const std::string name =
            MemberFrameName(*entry, source.state, source.lod,
                            Extras(node).renderPath == "alpha", Node(pivot).gltfIndex);
        if (name == plan_.frames[static_cast<size_t>(pivotFrame)].name) {
            return pivotFrame;
        }
        const std::string key = std::to_string(pivotFrame) + "/" + name;
        const auto found = memberFrames_.find(key);
        if (found != memberFrames_.end()) {
            return found->second;
        }
        const int frame = AddFrame(name, pivotFrame, worlds_[static_cast<size_t>(pivotFrame)]);
        memberFrames_.emplace(key, frame);
        return frame;
    }

    // The frame a mesh goes to and the transform into that frame's space.
    int MeshFrame(int node, model::Mat4& bake) {
        const TreeNode& source = Node(node);
        const int owner = source.owner;
        const NodeKind ownerKind = owner >= 0 ? Node(owner).kind : NodeKind::kRoleless;
        if (ownerKind == NodeKind::kDummy || ownerKind == NodeKind::kMount) {
            core::Log("node %s: meshes below dummies and upgrade mounts are ignored",
                      source.node->name ? source.node->name : "");
            return -1;
        }
        int anchor = node;
        int frame = frameOf_[static_cast<size_t>(node)];
        if (ownerKind == NodeKind::kExtra) {
            anchor = owner;
            frame = frameOf_[static_cast<size_t>(owner)];
        } else if (ownerKind == NodeKind::kPart) {
            anchor = PivotOf(node);
            frame = MemberFrame(node, anchor);
        }
        bake = model::Multiply(model::InverseAffine(model::RigidPart(Node(anchor).world)),
                               source.world);
        return frame;
    }

    void PlaceMesh(int node) {
        model::Mat4 bake = model::Identity();
        const int frame = MeshFrame(node, bake);
        if (frame < 0) {
            return;
        }
        const auto found = atomicOf_.find(frame);
        if (found != atomicOf_.end()) {
            plan_.atomics[static_cast<size_t>(found->second)].sources.push_back(
                {Node(node).node, bake});
            return;
        }
        atomicOf_.emplace(frame, static_cast<int>(plan_.atomics.size()));
        plan_.atomics.push_back({frame, {{Node(node).node, bake}}});
        // 2dfx go to the chassis atomic, else to the first atomic that stays
        // in the clump (extras leave it).
        const bool chassis = frame == ChassisFrame() && frame != 0;
        const NodeKind ownerKind =
            Node(node).owner >= 0 ? Node(Node(node).owner).kind : NodeKind::kRoleless;
        if (chassis || (plan_.effectAtomic < 0 && ownerKind != NodeKind::kExtra)) {
            plan_.effectAtomic = static_cast<int>(plan_.atomics.size() - 1);
        }
    }

    const model::GltfDocument& document_;
    const VehicleTree& tree_;
    VehicleClass class_;
    VehiclePlan& plan_;
    std::vector<int> frameOf_;
    std::vector<model::Mat4> worlds_;
    std::map<std::string, int> memberFrames_;
    std::map<int, int> atomicOf_;
};

}  // namespace

bool PlanVehicle(const model::GltfDocument& document, const VehicleTree& tree,
                 VehicleClass vehicleClass, const std::string& modelName, VehiclePlan& plan,
                 std::string& error) {
    Planner(document, tree, vehicleClass, plan).Run(modelName);
    if (plan.frames.size() < 2) {
        error = "the model has no frames below its root";
        return false;
    }
    return true;
}

}  // namespace vehicle
