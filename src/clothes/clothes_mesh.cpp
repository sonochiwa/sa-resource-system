#include "clothes/clothes_plan.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace clothes {
namespace {

constexpr size_t kMaxVertices = 65535;
constexpr char kVertexIdAttribute[] = "_VERTEX_ID";

struct Inputs {
    const cgltf_accessor* position = nullptr;
    const cgltf_accessor* normal = nullptr;
    const cgltf_accessor* uv0 = nullptr;
    const cgltf_accessor* uv1 = nullptr;
    const cgltf_accessor* joints = nullptr;
    const cgltf_accessor* weights = nullptr;
    const cgltf_accessor* vertexIds = nullptr;
};

Inputs FindInputs(const cgltf_primitive& primitive) {
    Inputs inputs;
    for (cgltf_size i = 0; i < primitive.attributes_count; ++i) {
        const cgltf_attribute& attribute = primitive.attributes[i];
        const bool first = attribute.index == 0;
        switch (attribute.type) {
        case cgltf_attribute_type_position: inputs.position = attribute.data; break;
        case cgltf_attribute_type_normal: inputs.normal = attribute.data; break;
        case cgltf_attribute_type_texcoord:
            inputs.uv0 = first ? attribute.data : inputs.uv0;
            inputs.uv1 = attribute.index == 1 ? attribute.data : inputs.uv1;
            break;
        case cgltf_attribute_type_joints:
            inputs.joints = first ? attribute.data : inputs.joints;
            break;
        case cgltf_attribute_type_weights:
            inputs.weights = first ? attribute.data : inputs.weights;
            break;
        default:
            if (attribute.name && std::strcmp(attribute.name, kVertexIdAttribute) == 0) {
                inputs.vertexIds = attribute.data;
            }
            break;
        }
    }
    return inputs;
}

// Vertex data as stored, converted to GTA axes only, so the vanilla floats
// come back bit for bit; a rebind moves positions and turns normals.
class MeshReader {
public:
    MeshReader(const ClothesSkeleton& skeleton, model::MeshData& target)
        : rebind(skeleton.rebind), change(skeleton.bindChange),
          normalMatrix(model::NormalMatrix(skeleton.bindChange)), mesh(target) {}

    bool Read(const model::GltfDocument& document, const cgltf_mesh& source, std::string& error) {
        const model::MeshExtras& extras = document.Mesh(&source);
        mesh.normalsWanted = extras.normals;
        mesh.lit = extras.lit;
        if (!mesh.normalsWanted) {
            error = "clothing normals must be enabled for native body blending";
            return false;
        }
        std::map<std::vector<const cgltf_accessor*>, uint32_t> shared;
        for (cgltf_size p = 0; p < source.primitives_count; ++p) {
            const cgltf_primitive& primitive = source.primitives[p];
            const Inputs inputs = FindInputs(primitive);
            if (primitive.type != cgltf_primitive_type_triangles || !inputs.position ||
                !inputs.joints || !inputs.weights) {
                error = "primitive " + std::to_string(p) +
                        " is no triangle list with POSITION, JOINTS_0 and WEIGHTS_0";
                return false;
            }
            if (!inputs.normal || !inputs.uv0) {
                error = "primitive " + std::to_string(p) +
                        " needs NORMAL and TEXCOORD_0 for native clothing body blending";
                return false;
            }
            const std::vector<const cgltf_accessor*> key = {
                inputs.position, inputs.normal, inputs.uv0,     inputs.uv1,
                inputs.joints,   inputs.weights, inputs.vertexIds};
            const auto found = shared.find(key);
            const uint32_t base = found != shared.end()
                                      ? found->second
                                      : static_cast<uint32_t>(mesh.positions.size());
            if (found == shared.end()) {
                shared.emplace(key, base);
                if (!Append(inputs, error)) {
                    return false;
                }
            }
            AppendTriangles(primitive, base, static_cast<uint32_t>(inputs.position->count),
                            static_cast<uint32_t>(p));
            mesh.materials.push_back(primitive.material);
        }
        return true;
    }

    std::vector<uint32_t> ids;

private:
    bool Append(const Inputs& inputs, std::string& error) {
        const size_t count = inputs.position->count;
        const bool first = mesh.positions.empty();
        const auto differs = [first](const cgltf_accessor* input, bool stored) {
            return !first && (input != nullptr) != stored;
        };
        if (differs(inputs.normal, !mesh.normals.empty()) ||
            differs(inputs.uv0, !mesh.uv0.empty()) || differs(inputs.uv1, !mesh.uv1.empty()) ||
            differs(inputs.vertexIds, !ids.empty())) {
            error = "the primitives carry different attributes";
            return false;
        }
        for (cgltf_size v = 0; v < count; ++v) {
            model::Vec3 value = {};
            cgltf_accessor_read_float(inputs.position, v, &value.x, 3);
            value = model::GltfToGta(value);
            mesh.positions.push_back(rebind ? model::TransformPoint(change, value) : value);
            if (inputs.normal) {
                cgltf_accessor_read_float(inputs.normal, v, &value.x, 3);
                value = model::GltfToGta(value);
                mesh.normals.push_back(rebind ? model::TransformNormal(normalMatrix, value)
                                              : value);
            }
            const cgltf_accessor* sets[2] = {inputs.uv0, inputs.uv1};
            std::vector<float>* targets[2] = {&mesh.uv0, &mesh.uv1};
            for (size_t set = 0; set < 2; ++set) {
                float uv[2] = {};
                if (sets[set]) {
                    cgltf_accessor_read_float(sets[set], v, uv, 2);
                    targets[set]->insert(targets[set]->end(), {uv[0], uv[1]});
                }
            }
            cgltf_uint joints[4] = {};
            std::array<float, 4> weights = {};
            cgltf_accessor_read_uint(inputs.joints, v, joints, 4);
            cgltf_accessor_read_float(inputs.weights, v, weights.data(), 4);
            mesh.joints.push_back({static_cast<uint8_t>(joints[0]), static_cast<uint8_t>(joints[1]),
                                   static_cast<uint8_t>(joints[2]),
                                   static_cast<uint8_t>(joints[3])});
            mesh.weights.push_back(weights);
            if (inputs.vertexIds) {
                float id = -1.0f;
                cgltf_accessor_read_float(inputs.vertexIds, v, &id, 1);
                ids.push_back(id >= 0.0f ? static_cast<uint32_t>(id) : UINT32_MAX);
            }
        }
        return true;
    }

    void AppendTriangles(const cgltf_primitive& primitive, uint32_t base, uint32_t count,
                         uint32_t material) {
        std::vector<uint32_t> indices;
        const cgltf_accessor* source = primitive.indices;
        for (cgltf_size i = 0; i < (source ? source->count : count); ++i) {
            indices.push_back(static_cast<uint32_t>(source ? cgltf_accessor_read_index(source, i)
                                                           : i));
        }
        for (size_t i = 0; i + 2 < indices.size(); i += 3) {
            if (indices[i] < count && indices[i + 1] < count && indices[i + 2] < count) {
                mesh.triangles.push_back(
                    {{base + indices[i], base + indices[i + 1], base + indices[i + 2]}, material});
            }
        }
    }

    bool rebind;
    model::Mat4 change;
    model::Mat4 normalMatrix;
    model::MeshData& mesh;
};
template <typename T>
void Keep(std::vector<T>& values, const std::vector<uint32_t>& kept, size_t width) {
    if (values.empty()) {
        return;
    }
    std::vector<T> result;
    result.reserve(kept.size() * width);
    for (const uint32_t index : kept) {
        result.insert(result.end(), values.begin() + index * width,
                      values.begin() + (index + 1) * width);
    }
    values.swap(result);
}

// Puts every vertex at its _VERTEX_ID; copies (an editor's split vertices,
// the converter's copies for repeated faces) give way to the first vertex of
// their ID.
bool RestoreVanillaOrder(model::MeshData& mesh, const std::vector<uint32_t>& ids,
                         std::string& error) {
    const uint32_t count = *std::max_element(ids.begin(), ids.end()) + 1;
    if (ids.size() != mesh.positions.size() || count == 0 || count > kMaxVertices) {
        error = "_VERTEX_ID values are out of range";
        return false;
    }
    std::vector<uint32_t> first(count, UINT32_MAX);
    for (size_t i = 0; i < ids.size(); ++i) {
        first[ids[i]] = std::min(first[ids[i]], static_cast<uint32_t>(i));
    }
    for (uint32_t id = 0; id < count; ++id) {
        if (first[id] == UINT32_MAX) {
            error = "no vertex has _VERTEX_ID " + std::to_string(id);
            return false;
        }
    }
    Keep(mesh.positions, first, 1);
    Keep(mesh.normals, first, 1);
    Keep(mesh.uv0, first, 2);
    Keep(mesh.uv1, first, 2);
    Keep(mesh.colors, first, 1);
    Keep(mesh.nightColors, first, 1);
    Keep(mesh.joints, first, 1);
    Keep(mesh.weights, first, 1);
    for (model::Triangle& triangle : mesh.triangles) {
        for (uint32_t& vertex : triangle.vertices) {
            vertex = ids[vertex];
        }
    }
    return true;
}

bool SameTriangles(const model::MeshData& a, const model::MeshData& b) {
    return a.triangles.size() == b.triangles.size() &&
           std::equal(a.triangles.begin(), a.triangles.end(), b.triangles.begin(),
                      [](const model::Triangle& x, const model::Triangle& y) {
                          return std::equal(std::begin(x.vertices), std::end(x.vertices),
                                            std::begin(y.vertices)) &&
                                 x.material == y.material;
                      });
}

bool FindShapes(const model::GltfDocument& document,
                std::array<const cgltf_node*, kShapeCount>& nodes, std::string& error) {
    const cgltf_data& data = document.data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const std::string& shape = document.Node(&data.nodes[i]).bodyShape;
        for (size_t s = 0; s < kShapeCount; ++s) {
            if (shape != kShapeNames[s]) {
                continue;
            }
            if (nodes[s] || !data.nodes[i].mesh || !data.nodes[i].skin) {
                error = "bodyShape " + shape + " is repeated or not on a skinned mesh node";
                return false;
            }
            nodes[s] = &data.nodes[i];
        }
    }
    for (size_t s = 0; s < kShapeCount; ++s) {
        if (!nodes[s]) {
            error = std::string("no skinned mesh node has bodyShape ") + kShapeNames[s];
            return false;
        }
    }
    return true;
}

}  // namespace

bool ReadShapeMesh(const model::GltfDocument& document, const cgltf_node& node,
                   const ClothesSkeleton& skeleton, model::MeshData& mesh, std::string& error) {
    MeshReader reader(skeleton, mesh);
    if (!reader.Read(document, *node.mesh, error) ||
        (!reader.ids.empty() && !RestoreVanillaOrder(mesh, reader.ids, error))) {
        return false;
    }
    const cgltf_skin& skin = *node.skin;
    std::vector<uint8_t> nodeOfJoint;
    for (cgltf_size j = 0; j < skin.joints_count; ++j) {
        const auto found = std::find(skeleton.jointNodes.begin(), skeleton.jointNodes.end(),
                                     skin.joints[j]);
        if (found == skeleton.jointNodes.end()) {
            error = "a joint of its skin is not a joint of normal's skin";
            return false;
        }
        nodeOfJoint.push_back(static_cast<uint8_t>(found - skeleton.jointNodes.begin()));
    }
    for (std::array<uint8_t, 4>& joints : mesh.joints) {
        for (uint8_t& joint : joints) {
            if (joint >= nodeOfJoint.size()) {
                error = "JOINTS_0 names joint " + std::to_string(joint) + " outside the skin";
                return false;
            }
            joint = nodeOfJoint[joint];
        }
    }
    return true;
}

bool PlanClothes(const model::GltfDocument& document, ClothesPlan& plan,
                 std::vector<std::string>& warnings, std::string& error) {
    std::array<const cgltf_node*, kShapeCount> nodes{};
    if (!FindShapes(document, nodes, error) ||
        !PlanSkeleton(document, *nodes[kShapeNormal]->skin, plan.skeleton, error)) {
        return false;
    }
    if (plan.skeleton.rebind) {
        warnings.push_back("the meshes are bound outside the joints' rest space; moved into it");
    }
    for (size_t s = 0; s < kShapeCount; ++s) {
        if (!ReadShapeMesh(document, *nodes[s], plan.skeleton, plan.meshes[s], error)) {
            error = std::string(kShapeNames[s]) + ": " + error;
            return false;
        }
    }
    const model::MeshData& normal = plan.meshes[kShapeNormal];
    for (size_t s = kShapeFat; s < kShapeCount; ++s) {
        if (plan.meshes[s].positions.size() != normal.positions.size() ||
            plan.meshes[s].materials.size() != normal.materials.size() ||
            !SameTriangles(plan.meshes[s], normal)) {
            error = std::string(kShapeNames[s]) +
                    ": vertex count, primitive layout or index buffers differ from normal's";
            return false;
        }
    }
    return true;
}

}  // namespace clothes
