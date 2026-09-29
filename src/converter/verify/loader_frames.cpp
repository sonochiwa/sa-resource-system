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

// Positions by the bake, normals by its inverse transpose made unit length
// again, as the loader bakes a mesh (model/mesh_data.cpp).
void TransformVertex(VertexState& vertex, const convert::Matrix4& transform,
                     const convert::Matrix4& normalMatrix) {
    const auto& p = vertex.position;
    const convert::Vec3d moved = convert::TransformPoint(transform, {p[0], p[1], p[2]});
    vertex.position = {static_cast<float>(moved.x), static_cast<float>(moved.y),
                       static_cast<float>(moved.z)};
    const auto& n = vertex.normal;
    const convert::Vec3d turned = convert::TransformNormal(normalMatrix, {n[0], n[1], n[2]});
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
    const convert::Matrix4 normalMatrix = convert::NormalMatrix(transform);
    for (VertexState vertex : source.vertices) {
        if (!identity) {
            TransformVertex(vertex, transform, normalMatrix);
        }
        target.vertices.push_back(vertex);
    }
    // A mirroring bake turns the faces inside out; the loader reverses them.
    const bool mirrored = convert::Determinant3(transform) < 0.0;
    for (const std::array<uint32_t, 3>& triangle : source.triangles) {
        target.triangles.push_back({triangle[0] + vertexBase,
                                    triangle[mirrored ? 2 : 1] + vertexBase,
                                    triangle[mirrored ? 1 : 2] + vertexBase});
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
          states(count), lods(count), frameOf(count, -1), meshFrame(count, -1) {}

    LoaderFrames Run() {
        result.nodeFrames.assign(count, std::string());
        result.nodeNotes.assign(count, std::string());
        for (size_t i = 0; i < count; ++i) {
            Prepare(static_cast<int>(i));
        }
        ChoosePivots();
        FindTemplates();
        // Mounts and extras hang from part frames that may come later in node order.
        for (const bool late : {false, true}) {
            for (size_t i = 0; i < count; ++i) {
                if ((kinds[i] == Kind::Mount || kinds[i] == Kind::Extra) == late) {
                    EmitFrame(static_cast<int>(i));
                }
            }
        }
        for (const auto& [key, pivot] : pivots) {
            EmitPivotMeshFrame(pivot);
        }
        for (size_t i = 0; i < count; ++i) {
            PlaceMesh(static_cast<int>(i));
        }
        return result;
    }

private:
    const TreeNode& Node(int node) const { return nodes[static_cast<size_t>(node)]; }
    Kind KindAt(int node) const { return kinds[static_cast<size_t>(node)]; }
    bool HasMesh(int node) const { return Node(node).geometry >= 0; }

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

    int PivotOf(int node) const {
        const std::string key = OwnerKey(node);
        return key.empty() ? -1 : pivots.at(key);
    }

    const convert::PivotEntry* EntryOf(int pivot) const {
        return convert::FindPivotByRole(vehicleClass, Stateless(Node(pivot).part));
    }

    // Damageable parts and the main wheel: the engine moves the atomics of
    // every frame below the pivot to the pivot and discards their transforms.
    bool Collapsed(int pivot) const {
        const convert::PivotEntry* entry = EntryOf(pivot);
        return entry != nullptr && (entry->damageable || entry->mainWheel);
    }

    // The main wheel's template is the first mesh of the part in node order.
    void FindTemplates() {
        for (size_t i = 0; i < count; ++i) {
            const int node = static_cast<int>(i);
            const int pivot = PivotOf(node);
            const convert::PivotEntry* entry = pivot >= 0 ? EntryOf(pivot) : nullptr;
            if (entry != nullptr && entry->mainWheel && HasMesh(node) &&
                templates.count(pivot) == 0) {
                templates[pivot] = node;
            }
        }
    }

    bool IsTemplate(int node) const {
        const auto found = templates.find(PivotOf(node));
        return found != templates.end() && found->second == node;
    }

    bool IsMember(int node) const {
        return KindAt(node) == Kind::Roleless && HasMesh(node) && PivotOf(node) >= 0;
    }

    bool IsFrameNode(int node) const {
        switch (KindAt(node)) {
        case Kind::Root:
        case Kind::Dummy:
        case Kind::Mount:
        case Kind::Extra:
            return true;
        case Kind::Part:
            return PivotOf(node) == node;
        case Kind::Roleless:
            break;
        }
        // A mesh below a dummy, mount or extra belongs to it and makes no frame.
        const int owner = owners[static_cast<size_t>(node)];
        return Node(node).gtasa || (HasMesh(node) && owner < 0);
    }

    // The frame a node's children hang from; a part's role nodes without a
    // frame of their own stand for its pivot frame.
    int StandInFrame(int node) const {
        if (frameOf[static_cast<size_t>(node)] >= 0) {
            return frameOf[static_cast<size_t>(node)];
        }
        return KindAt(node) == Kind::Part ? frameOf[static_cast<size_t>(PivotOf(node))] : -1;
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
            const convert::PivotEntry* entry = KindAt(a) == Kind::Part ? EntryOf(a) : nullptr;
            if (entry != nullptr && entry->id > 0) {
                return StandInFrame(a);
            }
        }
        return ChassisFrame();
    }

    int ChassisFrame() const {
        for (const auto& [key, pivot] : pivots) {
            const convert::PivotEntry* entry = EntryOf(pivot);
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

    // A member frame of a collapsed part sits at identity under the pivot;
    // elsewhere it keeps its node's transform like any other frame.
    int AddMemberFrame(int node, const std::string& name) {
        const int pivot = PivotOf(node);
        if (Collapsed(pivot)) {
            const int pivotFrame = frameOf[static_cast<size_t>(pivot)];
            return AddFrame(name, pivotFrame, frameWorlds[static_cast<size_t>(pivotFrame)]);
        }
        return AddFrame(name, ParentFrame(node), world[static_cast<size_t>(node)]);
    }

    // Part frames and upgrade mounts keep position and rotation, every other
    // frame its node's transform (format.md 5.2).
    convert::Matrix4 FrameWorld(int node) const {
        const Kind kind = KindAt(node);
        const convert::Matrix4& full = world[static_cast<size_t>(node)];
        return kind == Kind::Part || kind == Kind::Mount ? convert::RebuiltFrame(full) : full;
    }

    std::string RoleName(int node) const {
        std::string name;
        std::string error;
        const convert::PartRole part =
            KindAt(node) == Kind::Part ? Stateless(Node(node).part) : Node(node).part;
        if (!convert::FrameNameForRole(vehicleClass, part, name, error)) {
            problems.push_back("node " + Node(node).name + ": " + error);
        }
        return name;
    }

    std::string CanonicalName(int node, int pivot) const {
        const size_t i = static_cast<size_t>(node);
        const convert::PivotEntry* entry = EntryOf(pivot);
        return entry == nullptr
                   ? RoleName(pivot)
                   : convert::MemberFrameName(*entry, states[i], lods[i],
                                              Node(node).renderPath == "alpha",
                                              Node(pivot).nodeIndex);
    }

    std::string RolelessName(int node) const {
        const size_t i = static_cast<size_t>(node);
        return convert::RolelessFrameName(Node(node).name, states[i], lods[i],
                                          Node(node).renderPath == "alpha", Node(node).nodeIndex,
                                          vehicleClass);
    }

    void SetFrame(int node, int frame, bool mesh) {
        const size_t i = static_cast<size_t>(node);
        frameOf[i] = frame;
        meshFrame[i] = mesh ? frame : meshFrame[i];
        result.nodeFrames[i] = result.frames[static_cast<size_t>(frame)].name;
    }

    void EmitFrame(int node) {
        const Kind kind = KindAt(node);
        if (kind == Kind::Root) {
            SetFrame(node, AddFrame(modelName, -1, convert::Matrix4{}), false);
            return;
        }
        if (IsTemplate(node) && PivotOf(node) != node) {
            return;
        }
        if (IsMember(node)) {
            SetFrame(node, AddMemberFrame(node, RolelessName(node)), true);
            return;
        }
        if (kind == Kind::Part && PivotOf(node) != node) {
            // Another role node of the part makes a frame only for its mesh.
            if (HasMesh(node)) {
                SetFrame(node, AddMemberFrame(node, CanonicalName(node, PivotOf(node))), true);
            }
            return;
        }
        if (!IsFrameNode(node)) {
            return;
        }
        std::string name;
        int parent = ParentFrame(node);
        if (kind == Kind::Roleless) {
            name = RolelessName(node);
        } else {
            name = RoleName(node);
            parent = kind == Kind::Mount ? PartFrameWithId(node) : parent;
            parent = kind == Kind::Extra ? (ExtrasUnderRoot(vehicleClass) ? 0 : ChassisFrame())
                                         : parent;
        }
        const int frame = AddFrame(name, parent, FrameWorld(node));
        SetFrame(node, frame, kind == Kind::Roleless || kind == Kind::Extra);
    }

    // The pivot's own mesh, or the main wheel's template, goes to the frame
    // its state and lod name: the pivot itself or a canonical child frame.
    void EmitPivotMeshFrame(int pivot) {
        const auto found = templates.find(pivot);
        const int mesh = found != templates.end() ? found->second : (HasMesh(pivot) ? pivot : -1);
        if (mesh < 0) {
            return;
        }
        const int pivotFrame = frameOf[static_cast<size_t>(pivot)];
        const std::string name = CanonicalName(mesh, pivot);
        meshFrame[static_cast<size_t>(mesh)] =
            name == result.frames[static_cast<size_t>(pivotFrame)].name
                ? pivotFrame
                : AddFrame(name, pivotFrame, frameWorlds[static_cast<size_t>(pivotFrame)]);
    }

    // Meshes below an extra merge into the extra's atomic; below a dummy or
    // upgrade mount they are dropped.
    int MeshFrame(int node) {
        const size_t i = static_cast<size_t>(node);
        const int owner = owners[i];
        if (owner >= 0 && KindAt(owner) == Kind::Extra) {
            return frameOf[static_cast<size_t>(owner)];
        }
        if (owner >= 0 && (KindAt(owner) == Kind::Dummy || KindAt(owner) == Kind::Mount)) {
            result.nodeNotes[i] = "mesh below a dummy or upgrade mount, which the loader ignores";
            return -1;
        }
        return meshFrame[i];
    }

    void PlaceMesh(int node) {
        const TreeNode& source = Node(node);
        if (source.geometry < 0 || KindAt(node) == Kind::Root) {
            return;
        }
        const int frameIndex = MeshFrame(node);
        if (frameIndex < 0) {
            return;
        }
        const convert::Matrix4 bake = convert::Multiply(
            convert::InverseAffine(frameWorlds[static_cast<size_t>(frameIndex)]),
            world[static_cast<size_t>(node)]);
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
    std::vector<int> meshFrame;
    std::vector<convert::Matrix4> frameWorlds;
    std::map<std::string, int> pivots;
    std::map<int, int> templates;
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
