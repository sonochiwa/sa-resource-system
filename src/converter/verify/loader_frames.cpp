#include "converter/verify/loader_frames.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace verify {

namespace {

constexpr double kIdentityTolerance = 1e-9;

enum class Kind { Root, Part, Dummy, Mount, Extra, Roleless };

Kind KindOf(const TreeNode& node) {
    const std::string& role = node.part.role;
    if (node.root) {
        return Kind::Root;
    }
    if (role.empty()) {
        return Kind::Roleless;
    }
    if (role == "dummy") {
        return Kind::Dummy;
    }
    if (role == "upgradeMount") {
        return Kind::Mount;
    }
    return role == "extra" ? Kind::Extra : Kind::Part;
}

std::string PartKey(const convert::PartRole& part) {
    return part.role + "|" + part.side + "|" + std::to_string(part.index) + "|" + part.motion;
}

convert::PartRole Stateless(convert::PartRole part) {
    part.state.clear();
    part.lod.clear();
    return part;
}

// Classes whose extras the engine attaches to the clump root instead of frame ID 1.
bool ExtrasUnderRoot(convert::VehicleClass vehicleClass) {
    using convert::VehicleClass;
    return vehicleClass == VehicleClass::Boat || vehicleClass == VehicleClass::Train ||
           vehicleClass == VehicleClass::RcHeli || vehicleClass == VehicleClass::RcPlane ||
           vehicleClass == VehicleClass::Trailer;
}

void TransformVertex(VertexState& vertex, const convert::Matrix4& transform) {
    const auto& p = vertex.position;
    const convert::Vec3d moved = convert::TransformPoint(transform, {p[0], p[1], p[2]});
    vertex.position = {static_cast<float>(moved.x), static_cast<float>(moved.y),
                       static_cast<float>(moved.z)};
    convert::Matrix4 rotation = transform;
    rotation.At(0, 3) = rotation.At(1, 3) = rotation.At(2, 3) = 0.0;
    const auto& n = vertex.normal;
    const convert::Vec3d turned = convert::TransformPoint(rotation, {n[0], n[1], n[2]});
    vertex.normal = {static_cast<float>(turned.x), static_cast<float>(turned.y),
                     static_cast<float>(turned.z)};
}

void AppendGeometry(GeometryState& target, const GeometryState& source,
                    const convert::Matrix4& transform, bool first) {
    if (first) {
        target = source;
        target.vertices.clear();
        target.triangles.clear();
        target.triangleMaterials.clear();
        target.materials.clear();
    } else {
        // A merged geometry has what any of its members has.
        target.normals = target.normals || source.normals;
        target.lit = target.lit || source.lit;
        target.prelit = target.prelit || source.prelit;
        target.night = target.night || source.night;
        target.modulate = target.modulate || source.modulate;
        target.texCoordSets = std::max(target.texCoordSets, source.texCoordSets);
        target.pipeline = target.pipeline.empty() ? source.pipeline : target.pipeline;
    }
    const uint32_t vertexBase = static_cast<uint32_t>(target.vertices.size());
    const int materialBase = static_cast<int>(target.materials.size());
    const bool identity = convert::IsIdentity(transform, kIdentityTolerance);
    for (VertexState vertex : source.vertices) {
        if (!identity) {
            TransformVertex(vertex, transform);
        }
        target.vertices.push_back(vertex);
    }
    for (const std::array<uint32_t, 3>& triangle : source.triangles) {
        target.triangles.push_back(
            {triangle[0] + vertexBase, triangle[1] + vertexBase, triangle[2] + vertexBase});
    }
    for (int material : source.triangleMaterials) {
        target.triangleMaterials.push_back(material + materialBase);
    }
    target.materials.insert(target.materials.end(), source.materials.begin(),
                            source.materials.end());
}

class Builder {
public:
    Builder(const std::vector<TreeNode>& tree, const std::vector<GeometryState>& raw,
            convert::VehicleClass type, std::string model, std::vector<std::string>& messages)
        : nodes(tree), geometries(raw), vehicleClass(type), modelName(std::move(model)),
          problems(messages), count(tree.size()), world(count), kinds(count), owners(count, -1),
          states(count), lods(count), frameOf(count, -1) {}

    LoaderFrames Run() {
        result.nodeFrames.assign(count, std::string());
        result.nodeNotes.assign(count, std::string());
        for (size_t i = 0; i < count; ++i) {
            Prepare(static_cast<int>(i));
        }
        ChoosePivots();
        // Mounts and extras hang from part frames that may come later in node order.
        for (const bool late : {false, true}) {
            for (size_t i = 0; i < count; ++i) {
                if ((kinds[i] == Kind::Mount || kinds[i] == Kind::Extra) == late) {
                    EmitFrame(static_cast<int>(i));
                }
            }
        }
        for (size_t i = 0; i < count; ++i) {
            PlaceMesh(static_cast<int>(i));
        }
        return result;
    }

private:
    const TreeNode& Node(int node) const { return nodes[static_cast<size_t>(node)]; }
    Kind KindAt(int node) const { return kinds[static_cast<size_t>(node)]; }

    // Nodes come parent first, so ancestors are prepared before descendants.
    void Prepare(int node) {
        const TreeNode& source = Node(node);
        const size_t i = static_cast<size_t>(node);
        kinds[i] = KindOf(source);
        const bool hasParent = !source.root && source.parent >= 0;
        world[i] = hasParent ? convert::Multiply(world[static_cast<size_t>(source.parent)],
                                                 source.local)
                             : convert::Matrix4{};
        const bool role = kinds[i] != Kind::Roleless && kinds[i] != Kind::Root;
        owners[i] = role ? node : (hasParent ? owners[static_cast<size_t>(source.parent)] : -1);
        states[i] = source.part.state;
        lods[i] = source.part.lod;
        // State and lod are inherited up to and including the nearest role node.
        if (kinds[i] == Kind::Roleless && hasParent) {
            const size_t parent = static_cast<size_t>(source.parent);
            const bool parentInherits = kinds[parent] == Kind::Roleless ||
                                        (owners[i] >= 0 && owners[i] == source.parent);
            if (parentInherits) {
                states[i] = states[i].empty() ? states[parent] : states[i];
                lods[i] = lods[i].empty() ? lods[parent] : lods[i];
            }
        }
    }

    std::string OwnerKey(int node) const {
        const int owner = owners[static_cast<size_t>(node)];
        return owner >= 0 && KindAt(owner) == Kind::Part ? PartKey(Node(owner).part)
                                                          : std::string();
    }

    // The role node without state and lod carries the pivot, else the ok one,
    // else the first. Two role nodes with one key, state and lod are an error.
    void ChoosePivots() {
        std::set<std::string> seen;
        for (size_t i = 0; i < count; ++i) {
            const convert::PartRole& part = nodes[i].part;
            if (kinds[i] == Kind::Roleless || kinds[i] == Kind::Root) {
                continue;
            }
            const bool damagedMount = kinds[i] == Kind::Mount && part.state == "damaged";
            const std::string key = PartKey(part) + "|" + part.dummy + "|" + part.upgradeSlot +
                                    (damagedMount ? "|d" : "");
            if (!seen.insert(key + "|" + part.state + "|" + part.lod).second) {
                problems.push_back("two role nodes " + key + " with the same state and lod");
            }
            if (kinds[i] != Kind::Part) {
                continue;
            }
            const auto found = pivots.find(PartKey(part));
            if (found == pivots.end()) {
                pivots[PartKey(part)] = static_cast<int>(i);
                continue;
            }
            const convert::PartRole& current = Node(found->second).part;
            const bool plain = part.state.empty() && part.lod.empty();
            const bool currentPlain = current.state.empty() && current.lod.empty();
            if (!currentPlain && (plain || (current.state != "ok" && part.state == "ok"))) {
                found->second = static_cast<int>(i);
            }
        }
    }

    bool IsMember(int node) const {
        return KindAt(node) == Kind::Roleless && Node(node).geometry >= 0 &&
               !OwnerKey(node).empty();
    }

    bool IsFrameNode(int node) const {
        switch (KindAt(node)) {
        case Kind::Root:
        case Kind::Dummy:
        case Kind::Mount:
        case Kind::Extra:
            return true;
        case Kind::Part:
            return pivots.at(PartKey(Node(node).part)) == node;
        case Kind::Roleless:
            break;
        }
        if (IsMember(node)) {
            return false;
        }
        // A mesh below a dummy, mount or extra belongs to it and makes no frame.
        const int owner = owners[static_cast<size_t>(node)];
        return Node(node).gtasa || (Node(node).geometry >= 0 && owner < 0);
    }

    // The frame a node's children hang from when they look upwards.
    int StandInFrame(int node) const {
        if (KindAt(node) == Kind::Part || IsMember(node)) {
            return frameOf[static_cast<size_t>(pivots.at(OwnerKey(node)))];
        }
        return IsFrameNode(node) ? frameOf[static_cast<size_t>(node)] : -1;
    }

    int ParentFrame(int node) const {
        for (int a = Node(node).parent; a >= 0; a = Node(a).parent) {
            const Kind kind = KindAt(a);
            if (kind == Kind::Dummy || kind == Kind::Mount || kind == Kind::Extra) {
                continue;
            }
            const int frame = StandInFrame(a);
            if (frame >= 0) {
                return frame;
            }
        }
        return 0;
    }

    int PartFrameWithId(int node) const {
        for (int a = Node(node).parent; a >= 0; a = Node(a).parent) {
            if (KindAt(a) != Kind::Part) {
                continue;
            }
            const convert::PivotEntry* entry =
                convert::FindPivotByRole(vehicleClass, Stateless(Node(a).part));
            if (entry != nullptr && entry->id > 0) {
                return StandInFrame(a);
            }
        }
        return ChassisFrame();
    }

    int ChassisFrame() const {
        for (const auto& [key, pivot] : pivots) {
            const convert::PivotEntry* entry =
                convert::FindPivotByRole(vehicleClass, Stateless(Node(pivot).part));
            if (entry != nullptr && entry->id == 1) {
                return frameOf[static_cast<size_t>(pivot)];
            }
        }
        return 0;
    }

    int AddFrame(const std::string& name, int parentFrame, const convert::Matrix4& frameWorld) {
        FrameState frame;
        frame.name = name;
        frame.parent = parentFrame < 0 ? std::string() : result.frames[parentFrame].name;
        const convert::Matrix4 parentWorld =
            parentFrame < 0 ? convert::Matrix4{} : frameWorlds[static_cast<size_t>(parentFrame)];
        frame.local = convert::Multiply(convert::InverseAffine(parentWorld), frameWorld);
        result.frames.push_back(frame);
        frameWorlds.push_back(frameWorld);
        return static_cast<int>(result.frames.size() - 1);
    }

    std::string RoleName(int node) {
        std::string name;
        std::string error;
        const convert::PartRole part =
            KindAt(node) == Kind::Part ? Stateless(Node(node).part) : Node(node).part;
        if (!convert::FrameNameForRole(vehicleClass, part, name, error)) {
            problems.push_back("node " + Node(node).name + ": " + error);
        }
        return name;
    }

    // A role-less frame inside a part never takes the name of one of the
    // part's member frames (a meshless vanilla duplicate such as a second
    // bonnet_ok); it becomes node<N> instead.
    std::string RolelessName(int node) const {
        const size_t i = static_cast<size_t>(node);
        const bool alpha = Node(node).renderPath == "alpha";
        const std::string name = convert::RolelessFrameName(Node(node).name, states[i], lods[i],
                                                            alpha, Node(node).nodeIndex,
                                                            vehicleClass);
        const std::string key = OwnerKey(node);
        if (key.empty()) {
            return name;
        }
        const int pivot = pivots.at(key);
        const convert::PivotEntry* entry =
            convert::FindPivotByRole(vehicleClass, Stateless(Node(pivot).part));
        const bool clash = entry != nullptr &&
                           SameName(name, convert::MemberFrameName(*entry, states[i], lods[i],
                                                                   alpha, Node(pivot).nodeIndex));
        return clash ? "node" + std::to_string(Node(node).nodeIndex) +
                           convert::StateSuffix(states[i], lods[i])
                     : name;
    }

    void EmitFrame(int node) {
        const size_t i = static_cast<size_t>(node);
        if (KindAt(node) == Kind::Root) {
            frameOf[i] = AddFrame(modelName, -1, convert::Matrix4{});
        } else if (IsFrameNode(node)) {
            std::string name;
            int parent = ParentFrame(node);
            if (KindAt(node) == Kind::Roleless) {
                name = RolelessName(node);
            } else {
                name = RoleName(node);
                parent = KindAt(node) == Kind::Mount ? PartFrameWithId(node) : parent;
                parent = KindAt(node) == Kind::Extra
                             ? (ExtrasUnderRoot(vehicleClass) ? 0 : ChassisFrame())
                             : parent;
            }
            frameOf[i] = AddFrame(name, parent, convert::RigidPart(world[i]));
        }
        if (frameOf[i] >= 0) {
            result.nodeFrames[i] = result.frames[static_cast<size_t>(frameOf[i])].name;
        }
    }

    // The frame a mesh goes to and the transform into that frame's space.
    int MeshFrame(int node, convert::Matrix4& bake) {
        const size_t i = static_cast<size_t>(node);
        const int owner = owners[i];
        if (owner >= 0 && (KindAt(owner) == Kind::Dummy || KindAt(owner) == Kind::Mount)) {
            result.nodeNotes[i] = "mesh below a dummy or upgrade mount, which the loader ignores";
            return -1;
        }
        int frame = frameOf[i];
        int anchor = node;
        if (owner >= 0 && KindAt(owner) == Kind::Extra) {
            anchor = owner;
            frame = frameOf[static_cast<size_t>(owner)];
        } else if (owner >= 0 && KindAt(owner) == Kind::Part) {
            anchor = pivots.at(OwnerKey(node));
            frame = MemberFrame(node, anchor);
        }
        bake = convert::Multiply(convert::InverseAffine(convert::RigidPart(world[anchor])),
                                 world[i]);
        return frame;
    }

    int MemberFrame(int node, int pivot) {
        const size_t i = static_cast<size_t>(node);
        const convert::PivotEntry* entry =
            convert::FindPivotByRole(vehicleClass, Stateless(Node(pivot).part));
        const int pivotFrame = frameOf[static_cast<size_t>(pivot)];
        if (entry == nullptr) {
            return pivotFrame;
        }
        const std::string name =
            convert::MemberFrameName(*entry, states[i], lods[i], Node(node).renderPath == "alpha",
                                     Node(pivot).nodeIndex);
        if (name == result.frames[static_cast<size_t>(pivotFrame)].name) {
            return pivotFrame;
        }
        const std::string key = std::to_string(pivotFrame) + "/" + name;
        const auto found = memberFrames.find(key);
        if (found != memberFrames.end()) {
            return found->second;
        }
        const int frame = AddFrame(name, pivotFrame, frameWorlds[static_cast<size_t>(pivotFrame)]);
        memberFrames.emplace(key, frame);
        return frame;
    }

    void PlaceMesh(int node) {
        const TreeNode& source = Node(node);
        if (source.geometry < 0) {
            return;
        }
        convert::Matrix4 bake;
        const int frameIndex = MeshFrame(node, bake);
        if (frameIndex < 0) {
            return;
        }
        FrameState& frame = result.frames[static_cast<size_t>(frameIndex)];
        result.nodeFrames[static_cast<size_t>(node)] = frame.name;
        const bool first = frame.geometry < 0;
        if (first) {
            frame.geometry = static_cast<int>(result.geometries.size());
            result.geometries.emplace_back();
        }
        AppendGeometry(result.geometries[static_cast<size_t>(frame.geometry)],
                       geometries[static_cast<size_t>(source.geometry)], bake, first);
    }

    const std::vector<TreeNode>& nodes;
    const std::vector<GeometryState>& geometries;
    convert::VehicleClass vehicleClass;
    std::string modelName;
    std::vector<std::string>& problems;
    size_t count;
    std::vector<convert::Matrix4> world;
    std::vector<Kind> kinds;
    std::vector<int> owners;
    std::vector<std::string> states;
    std::vector<std::string> lods;
    std::vector<int> frameOf;
    std::vector<convert::Matrix4> frameWorlds;
    std::map<std::string, int> pivots;
    std::map<std::string, int> memberFrames;
    LoaderFrames result;
};

}

LoaderFrames BuildLoaderFrames(const std::vector<TreeNode>& nodes,
                               const std::vector<GeometryState>& geometries,
                               convert::VehicleClass vehicleClass, const std::string& modelName,
                               std::vector<std::string>& problems) {
    return Builder(nodes, geometries, vehicleClass, modelName, problems).Run();
}

}
