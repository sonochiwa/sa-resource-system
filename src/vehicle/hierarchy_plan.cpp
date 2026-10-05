#include "vehicle/hierarchy_plan.h"

#include "core/log.h"
#include "vehicle/frame_names.h"

#include <algorithm>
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
          frameOf_(tree.nodes.size(), -1), meshFrame_(tree.nodes.size(), -1) {}

    void Run(const std::string& modelName) {
        FindTemplates();
        // Frames go in node order, so siblings keep the order of their nodes;
        // a mount or extra whose part frame comes later in node order waits
        // for it.
        std::vector<int> late;
        for (size_t i = 0; i < tree_.nodes.size(); ++i) {
            if (HangsFromLaterFrame(static_cast<int>(i))) {
                late.push_back(static_cast<int>(i));
            } else {
                EmitFrame(static_cast<int>(i), modelName);
            }
        }
        for (const int node : late) {
            EmitFrame(node, modelName);
        }
        // The frames of the pivot meshes come last, so RwFrameAddChild puts
        // them first among their siblings, where the engine's main wheel
        // search looks (CVehicleModelInfo::PreprocessHierarchy descends
        // through first children, GetFirstObject and GetFirstChild at
        // 0x4C9083 and 0x4C9090, to the first frame with an atomic).
        for (const auto& [key, pivot] : tree_.pivots) {
            EmitPivotMeshFrame(pivot);
        }
        for (size_t i = 0; i < tree_.nodes.size(); ++i) {
            PlaceMesh(static_cast<int>(i));
        }
    }

    // The first frame name the engine cannot hold; empty when there is none.
    const std::string& Error() const { return error_; }

private:
    const TreeNode& Node(int node) const { return tree_.nodes[static_cast<size_t>(node)]; }
    const model::NodeExtras& Extras(int node) const { return document_.Node(Node(node).node); }
    bool HasMesh(int node) const { return Node(node).node->mesh != nullptr; }

    int PivotOf(int node) const {
        const int owner = Node(node).owner;
        return owner >= 0 && Node(owner).kind == NodeKind::kPart
                   ? tree_.pivots.at(PartKey(Extras(owner)))
                   : -1;
    }

    const PivotEntry* EntryOf(int pivot) const { return FindPivot(class_, Extras(pivot)); }

    // Damageable parts and the main wheel: PreprocessHierarchy (0x4C8E60)
    // runs CollapseFramesCB (0x4C8E30) on them (0x4C9147, 0x4C92D4), whose
    // MoveObjectsCB (0x4C7700) moves the atomics of every frame below the
    // pivot onto the pivot, so their transforms are lost.
    bool Collapsed(int pivot) const {
        const PivotEntry* entry = EntryOf(pivot);
        return entry && (entry->damageable || entry->mainWheel);
    }

    // The main wheel's template is the first mesh of the part in node order:
    // the pivot's own mesh, else the first member below it. The loader puts
    // its frame where PreprocessHierarchy's first-child search finds it (Run).
    void FindTemplates() {
        for (size_t i = 0; i < tree_.nodes.size(); ++i) {
            const int node = static_cast<int>(i);
            const int pivot = PivotOf(node);
            const PivotEntry* entry = pivot >= 0 ? EntryOf(pivot) : nullptr;
            if (entry && entry->mainWheel && HasMesh(node) && templateOf_.count(pivot) == 0) {
                templateOf_[pivot] = node;
            }
        }
    }

    bool IsTemplate(int node) const {
        const auto found = templateOf_.find(PivotOf(node));
        return found != templateOf_.end() && found->second == node;
    }

    // A role-less mesh node inside a part: its own atomic on its own frame.
    bool IsMember(int node) const {
        return Node(node).kind == NodeKind::kRoleless && HasMesh(node) && PivotOf(node) >= 0;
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
        // Every node is a frame (format.md 5.3), except a mesh below a dummy,
        // mount or extra, which belongs to it.
        return !HasMesh(node) || Node(node).owner < 0;
    }

    // The frame a node's children hang from; a part's role nodes without a
    // frame of their own stand for its pivot frame.
    int StandInFrame(int node) const {
        if (frameOf_[static_cast<size_t>(node)] >= 0) {
            return frameOf_[static_cast<size_t>(node)];
        }
        return Node(node).kind == NodeKind::kPart ? frameOf_[static_cast<size_t>(PivotOf(node))]
                                                  : -1;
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
            const PivotEntry* entry = EntryOf(pivot);
            if (entry && entry->id == kChassisId) {
                return frameOf_[static_cast<size_t>(pivot)];
            }
        }
        return 0;
    }

    // Upgrade mounts need a parent with a component ID.
    int PartFrameWithId(int node) const {
        for (int a = Node(node).parent; a >= 0; a = Node(a).parent) {
            const PivotEntry* entry = Node(a).kind == NodeKind::kPart ? EntryOf(a) : nullptr;
            if (entry && entry->id > 0) {
                return StandInFrame(a);
            }
        }
        return ChassisFrame();
    }

    // In the space of a frame: as stored when both keep their nodes' own
    // transforms (model::GltfDocument::Between).
    model::Mat4 InFrame(int frame, const cgltf_node* node, const model::Mat4& world) const {
        return document_.Between(Node(0).node, frameNodes_[static_cast<size_t>(frame)],
                                 worlds_[static_cast<size_t>(frame)], node, world);
    }

    // `node` is the node the frame takes its transform from, nullptr for a
    // frame at its parent's place.
    // A mount or extra whose part frame (EmitFrame) is not planned yet.
    bool HangsFromLaterFrame(int node) const {
        const NodeKind kind = Node(node).kind;
        if (kind == NodeKind::kExtra) {
            return !ExtrasUnderRoot(class_) && ChassisFrame() < 0;
        }
        if (kind != NodeKind::kMount) {
            return false;
        }
        for (int a = Node(node).parent; a >= 0; a = Node(a).parent) {
            const PivotEntry* entry = Node(a).kind == NodeKind::kPart ? EntryOf(a) : nullptr;
            if (entry && entry->id > 0) {
                return StandInFrame(a) < 0;
            }
        }
        return ChassisFrame() < 0;
    }

    int AddFrame(const std::string& name, int parent, const model::Mat4& world,
                 const cgltf_node* node = nullptr) {
        plan_.frames.push_back({name, parent, parent < 0 ? world : InFrame(parent, node, world)});
        worlds_.push_back(world);
        frameNodes_.push_back(node);
        return static_cast<int>(plan_.frames.size() - 1);
    }

    // A member frame of a collapsed part sits at identity under the pivot and
    // its transform goes into the mesh; elsewhere it keeps its node's
    // transform like any other frame.
    int AddMemberFrame(int node, const std::string& name) {
        const int pivot = PivotOf(node);
        if (Collapsed(pivot)) {
            model::NoteRigid(Node(node).node, Node(node).world,
                             model::RigidReason::kCollapsedMember, plan_.rigid);
            const int pivotFrame = frameOf_[static_cast<size_t>(pivot)];
            return AddFrame(name, pivotFrame, worlds_[static_cast<size_t>(pivotFrame)]);
        }
        return AddFrame(name, ParentFrame(node), Node(node).world, Node(node).node);
    }

    // Part frames and upgrade mounts keep position and rotation: the engine
    // writes rotations into the frames of moving parts and reads only the
    // position and rotation of a mount. Every other frame keeps its node's
    // transform.
    model::Mat4 FrameWorld(int node) {
        const TreeNode& source = Node(node);
        if (source.kind != NodeKind::kPart && source.kind != NodeKind::kMount) {
            return source.world;
        }
        return model::RigidFrame(source.node, source.world,
                                 source.kind == NodeKind::kPart
                                     ? model::RigidReason::kVehiclePart
                                     : model::RigidReason::kUpgradeMount,
                                 plan_.rigid);
    }

    std::string CanonicalName(int node, int pivot) {
        const TreeNode& source = Node(node);
        std::string name;
        std::string error;
        if (!MemberFrameName(*EntryOf(pivot), source.state, source.lod,
                             Extras(node).renderPath == "alpha", name, error)) {
            NoteError(error);
        }
        return name;
    }

    std::string RolelessName(int node) {
        const TreeNode& source = Node(node);
        std::string name;
        std::string error;
        if (!RolelessFrameName(source.node->name, source.state, source.lod,
                               Extras(node).renderPath == "alpha", class_, name, error)) {
            NoteError("node " + std::string(source.node->name ? source.node->name : "") + ": " +
                      error);
        }
        return name;
    }

    // The first frame name the engine cannot hold rejects the model.
    void NoteError(const std::string& error) {
        error_ = error_.empty() ? error : error_;
    }

    void EmitFrame(int node, const std::string& modelName) {
        const TreeNode& source = Node(node);
        const size_t i = static_cast<size_t>(node);
        if (source.kind == NodeKind::kRoot) {
            frameOf_[i] = AddFrame(modelName, -1, model::Identity(), source.node);
            return;
        }
        if (IsTemplate(node) && PivotOf(node) != node) {
            return;
        }
        if (IsMember(node)) {
            frameOf_[i] = meshFrame_[i] = AddMemberFrame(node, RolelessName(node));
            return;
        }
        if (source.kind == NodeKind::kPart && PivotOf(node) != node) {
            // Another role node of the part makes a frame only for its mesh.
            if (HasMesh(node)) {
                frameOf_[i] = meshFrame_[i] =
                    AddMemberFrame(node, CanonicalName(node, PivotOf(node)));
            }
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
        frameOf_[i] = AddFrame(name, parent, FrameWorld(node), source.node);
        if (source.kind == NodeKind::kRoleless || source.kind == NodeKind::kExtra) {
            meshFrame_[i] = frameOf_[i];
        }
    }

    // The pivot's own mesh, or the main wheel's template, goes to the frame
    // its state and lod name: the pivot itself, or a canonical child frame
    // such as "wheel" at identity.
    void EmitPivotMeshFrame(int pivot) {
        const auto found = templateOf_.find(pivot);
        const int mesh =
            found != templateOf_.end() ? found->second : (HasMesh(pivot) ? pivot : -1);
        if (mesh < 0) {
            return;
        }
        const int pivotFrame = frameOf_[static_cast<size_t>(pivot)];
        const std::string name = CanonicalName(mesh, pivot);
        if (name == plan_.frames[static_cast<size_t>(pivotFrame)].name) {
            meshFrame_[static_cast<size_t>(mesh)] = pivotFrame;
            return;
        }
        meshFrame_[static_cast<size_t>(mesh)] =
            AddFrame(name, pivotFrame, worlds_[static_cast<size_t>(pivotFrame)]);
    }

    // Meshes below an extra merge into the extra's atomic; below a dummy or
    // upgrade mount they are ignored.
    int MeshFrame(int node) const {
        const int owner = Node(node).owner;
        const NodeKind ownerKind = owner >= 0 ? Node(owner).kind : NodeKind::kRoleless;
        if (ownerKind == NodeKind::kExtra) {
            return frameOf_[static_cast<size_t>(owner)];
        }
        if (ownerKind == NodeKind::kDummy || ownerKind == NodeKind::kMount) {
            core::Log("node %s: meshes below dummies and upgrade mounts are ignored",
                      Node(node).node->name ? Node(node).node->name : "");
            return -1;
        }
        return meshFrame_[static_cast<size_t>(node)];
    }

    void PlaceMesh(int node) {
        if (!HasMesh(node) || Node(node).kind == NodeKind::kRoot) {
            return;
        }
        const int frame = MeshFrame(node);
        if (frame < 0) {
            return;
        }
        const model::Mat4 bake =
            InFrame(frame, Node(node).node, Node(node).world);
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
        const int owner = Node(node).owner;
        const NodeKind ownerKind = owner >= 0 ? Node(owner).kind : NodeKind::kRoleless;
        if (chassis || (plan_.effectAtomic < 0 && ownerKind != NodeKind::kExtra)) {
            plan_.effectAtomic = static_cast<int>(plan_.atomics.size() - 1);
        }
    }

    const model::GltfDocument& document_;
    const VehicleTree& tree_;
    VehicleClass class_;
    VehiclePlan& plan_;
    std::vector<int> frameOf_;
    std::vector<int> meshFrame_;
    std::vector<model::Mat4> worlds_;
    std::vector<const cgltf_node*> frameNodes_;
    std::map<int, int> templateOf_;
    std::map<int, int> atomicOf_;
    std::string error_;
};

// Atomics go into the clump in the order of their first mesh node in the
// nodes array (format.md 5.3).
void OrderAtomics(const model::GltfDocument& document, VehiclePlan& plan) {
    const auto first = [&](const AtomicPlan& atomic) {
        return cgltf_node_index(&document.data(), atomic.sources.front().node);
    };
    std::vector<size_t> order(plan.atomics.size());
    for (size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return first(plan.atomics[a]) < first(plan.atomics[b]);
    });
    std::vector<AtomicPlan> atomics;
    int effectAtomic = -1;
    for (const size_t i : order) {
        effectAtomic = static_cast<int>(i) == plan.effectAtomic
                           ? static_cast<int>(atomics.size())
                           : effectAtomic;
        atomics.push_back(std::move(plan.atomics[i]));
    }
    plan.atomics = std::move(atomics);
    plan.effectAtomic = effectAtomic;
}

}  // namespace

bool PlanVehicle(const model::GltfDocument& document, const VehicleTree& tree,
                 VehicleClass vehicleClass, const std::string& modelName, VehiclePlan& plan,
                 std::string& error) {
    Planner planner(document, tree, vehicleClass, plan);
    planner.Run(modelName);
    if (!planner.Error().empty()) {
        error = planner.Error();
        return false;
    }
    OrderAtomics(document, plan);
    if (plan.frames.size() < 2) {
        error = "the model has no frames below its root";
        return false;
    }
    return true;
}

}  // namespace vehicle
