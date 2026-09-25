#include "converter/verify/loader_frames.h"

#include <algorithm>
#include <map>
#include <utility>

namespace verify {

namespace {

constexpr double kIdentityTolerance = 1e-9;

bool IsPart(const convert::PartRole& part) {
    return !part.role.empty() && part.role != "root" && part.role != "dummy" &&
           part.role != "upgradeMount" && part.role != "extra";
}

std::string PartKey(const convert::PartRole& part) {
    return part.role + "|" + part.side + "|" + std::to_string(part.index) + "|" + part.motion;
}

convert::PartRole Stateless(convert::PartRole part) {
    part.state.clear();
    part.lod.clear();
    return part;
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
          problems(messages), world(tree.size()), owners(tree.size()) {}

    LoaderFrames Run() {
        result.nodeFrames.assign(nodes.size(), std::string());
        result.nodeNotes.assign(nodes.size(), std::string());
        for (size_t i = 0; i < nodes.size(); ++i) {
            ComputeWorld(static_cast<int>(i));
            owners[i] = Owner(static_cast<int>(i));
        }
        ChoosePivots();
        for (size_t i = 0; i < nodes.size(); ++i) {
            EmitNodeFrame(static_cast<int>(i));
        }
        ResolveParents();
        for (size_t i = 0; i < nodes.size(); ++i) {
            if (nodes[i].geometry >= 0) {
                PlaceGeometry(static_cast<int>(i));
            }
        }
        return result;
    }

private:
    const convert::Matrix4& ComputeWorld(int node) {
        if (computed.count(node) == 0) {
            const TreeNode& source = nodes[static_cast<size_t>(node)];
            world[static_cast<size_t>(node)] =
                source.root || source.parent < 0
                    ? convert::Matrix4{}
                    : convert::Multiply(ComputeWorld(source.parent), source.local);
            computed.insert({node, true});
        }
        return world[static_cast<size_t>(node)];
    }

    std::string Owner(int node) const {
        const TreeNode& source = nodes[static_cast<size_t>(node)];
        if (source.root) {
            return std::string();
        }
        if (IsPart(source.part)) {
            return PartKey(source.part);
        }
        if (!source.part.role.empty() || source.parent < 0) {
            return std::string();
        }
        const TreeNode& parent = nodes[static_cast<size_t>(source.parent)];
        return parent.root || (!parent.part.role.empty() && !IsPart(parent.part))
                   ? std::string()
                   : Owner(source.parent);
    }

    // The member without state or lod carries the part's pivot, else the ok member.
    void ChoosePivots() {
        for (size_t i = 0; i < nodes.size(); ++i) {
            const convert::PartRole& part = nodes[i].part;
            if (!IsPart(part)) {
                continue;
            }
            const std::string key = PartKey(part);
            const bool stateless = part.state.empty() && part.lod.empty();
            const auto found = pivots.find(key);
            if (found == pivots.end()) {
                pivots[key] = static_cast<int>(i);
                continue;
            }
            const convert::PartRole& current = nodes[static_cast<size_t>(found->second)].part;
            const bool currentStateless = current.state.empty() && current.lod.empty();
            if (stateless && currentStateless) {
                problems.push_back("part " + key + " has two members without state or lod");
            } else if (stateless || (!currentStateless && part.state == "ok")) {
                found->second = static_cast<int>(i);
            }
        }
    }

    // The pivot node of the nearest ancestor that belongs to another part, or -1.
    int ParentPivot(int node) const {
        const std::string& own = owners[static_cast<size_t>(node)];
        for (int a = nodes[static_cast<size_t>(node)].parent; a >= 0;
             a = nodes[static_cast<size_t>(a)].parent) {
            const std::string& owner = owners[static_cast<size_t>(a)];
            if (!owner.empty() && owner != own) {
                return pivots.at(owner);
            }
        }
        return -1;
    }

    // Classes whose table has a main wheel clone it to the other wheels;
    // trains, bikes and BMX keep every wheel's own mesh.
    bool IgnoredWheelMesh(const convert::PivotEntry* entry) const {
        if (entry == nullptr || std::string(entry->role) != "wheel" || entry->mainWheel ||
            vehicleClass == convert::VehicleClass::Train) {
            return false;
        }
        for (const convert::PivotEntry& other : convert::PivotTable(vehicleClass)) {
            if (other.mainWheel) {
                return true;
            }
        }
        return false;
    }

    int ChassisPivot() const {
        for (const auto& [key, pivot] : pivots) {
            if (nodes[static_cast<size_t>(pivot)].part.role == "chassis") {
                return pivot;
            }
        }
        return -1;
    }

    // The parent's frame name is filled in by ResolveParents once every node
    // has its frame, because a part's pivot may come after its members.
    void AddFrame(int node, const std::string& name, int parentNode) {
        FrameState frame;
        frame.name = name;
        const convert::Matrix4 parentWorld =
            parentNode < 0 ? convert::Matrix4{} : world[static_cast<size_t>(parentNode)];
        frame.local = convert::Multiply(convert::InverseAffine(parentWorld),
                                        world[static_cast<size_t>(node)]);
        frameIndex[name] = static_cast<int>(result.frames.size());
        parentNodes.push_back({result.frames.size(), parentNode});
        result.frames.push_back(frame);
        result.nodeFrames[static_cast<size_t>(node)] = name;
    }

    void ResolveParents() {
        for (const auto& [frame, parentNode] : parentNodes) {
            result.frames[frame].parent =
                parentNode < 0 ? modelName : result.nodeFrames[static_cast<size_t>(parentNode)];
        }
    }

    std::string RoleFrameName(const convert::PartRole& part, const std::string& nodeName) {
        std::string name;
        std::string error;
        if (!convert::FrameNameForRole(vehicleClass, part, name, error)) {
            problems.push_back("node " + nodeName + ": " + error);
        }
        return name;
    }

    void EmitNodeFrame(int node) {
        const TreeNode& source = nodes[static_cast<size_t>(node)];
        const std::string& role = source.part.role;
        if (source.root) {
            FrameState frame;
            frame.name = modelName;
            frameIndex[modelName] = static_cast<int>(result.frames.size());
            result.frames.push_back(frame);
            result.nodeFrames[static_cast<size_t>(node)] = modelName;
        } else if (IsPart(source.part)) {
            if (pivots.at(PartKey(source.part)) == node) {
                const std::string name = RoleFrameName(Stateless(source.part), source.name);
                pivotFrames[PartKey(source.part)] = name;
                AddFrame(node, name, ParentPivot(node));
            }
        } else if (role == "dummy") {
            AddFrame(node, RoleFrameName(source.part, source.name), -1);
        } else if (role == "upgradeMount") {
            const int parent = ParentPivot(node);
            AddFrame(node, RoleFrameName(source.part, source.name),
                     parent >= 0 ? parent : ChassisPivot());
        } else if (role == "extra") {
            // Extras hang from the chassis, or from the root for trailers (spec 5.1).
            AddFrame(node, RoleFrameName(source.part, source.name),
                     vehicleClass == convert::VehicleClass::Trailer ? -1 : ChassisPivot());
        } else if (owners[static_cast<size_t>(node)].empty()) {
            std::string name = source.name + convert::StateSuffix(source.part);
            if (convert::LoaderRewritesName(source.name, vehicleClass)) {
                name = "node<" + source.name + ">";
                result.nodeNotes[static_cast<size_t>(node)] =
                    "a role-less name the loader rewrites to node<N> (spec 3.4)";
            }
            AddFrame(node, name, ParentPivot(node));
        }
    }

    void PlaceGeometry(int node) {
        const TreeNode& source = nodes[static_cast<size_t>(node)];
        const std::string& owner = owners[static_cast<size_t>(node)];
        std::string target = result.nodeFrames[static_cast<size_t>(node)];
        convert::Matrix4 transform;
        if (!owner.empty()) {
            const int pivot = pivots.at(owner);
            const convert::PartRole& part = nodes[static_cast<size_t>(pivot)].part;
            const convert::PivotEntry* entry =
                convert::FindPivotByRole(vehicleClass, Stateless(part));
            if (IgnoredWheelMesh(entry)) {
                result.nodeNotes[static_cast<size_t>(node)] = "mesh on a wheel other than the "
                                                              "main wheel, which the loader "
                                                              "ignores (spec 5.1)";
                return;
            }
            const std::string suffix = convert::StateSuffix(source.part);
            const std::string pivotFrame = pivotFrames.at(owner);
            target = pivotFrame;
            if (entry != nullptr && !suffix.empty()) {
                target = convert::PivotStem(*entry) + suffix;
            } else if (entry != nullptr && entry->meshFrame != nullptr) {
                target = entry->meshFrame;
            }
            if (target != pivotFrame && frameIndex.count(target) == 0) {
                FrameState frame;
                frame.name = target;
                frame.parent = pivotFrame;
                frameIndex[target] = static_cast<int>(result.frames.size());
                result.frames.push_back(frame);
            }
            transform = convert::Multiply(convert::InverseAffine(world[static_cast<size_t>(pivot)]),
                                          world[static_cast<size_t>(node)]);
            if (node != pivot) {
                result.nodeFrames[static_cast<size_t>(node)] = target;
            }
        }
        FrameState& frame = result.frames[static_cast<size_t>(frameIndex.at(target))];
        const bool first = frame.geometry < 0;
        if (first) {
            frame.geometry = static_cast<int>(result.geometries.size());
            result.geometries.emplace_back();
        }
        AppendGeometry(result.geometries[static_cast<size_t>(frame.geometry)],
                       geometries[static_cast<size_t>(source.geometry)], transform, first);
    }

    const std::vector<TreeNode>& nodes;
    const std::vector<GeometryState>& geometries;
    convert::VehicleClass vehicleClass;
    std::string modelName;
    std::vector<std::string>& problems;
    std::vector<convert::Matrix4> world;
    std::map<int, bool> computed;
    std::vector<std::string> owners;
    std::map<std::string, int> pivots;
    std::map<std::string, std::string> pivotFrames;
    std::map<std::string, int> frameIndex;
    std::vector<std::pair<size_t, int>> parentNodes;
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
