#include "model/mesh_data.h"

#include "model/colour_space.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace model {
namespace {

constexpr Color kWhite = {255, 255, 255, 255};
// Padding for vertices of primitives without TANGENT: sign 0 marks them.
constexpr Tangent kNoTangent = {1.0f, 0.0f, 0.0f, 0.0f};

struct PrimitiveInputs {
    const cgltf_accessor* position = nullptr;
    const cgltf_accessor* normal = nullptr;
    const cgltf_accessor* uv0 = nullptr;
    const cgltf_accessor* uv1 = nullptr;
    std::array<const cgltf_accessor*, kMaxMoreUvSets> moreUvs{};
    const cgltf_accessor* color = nullptr;
    const cgltf_accessor* night = nullptr;
    const cgltf_accessor* tangent = nullptr;
    const cgltf_accessor* joints = nullptr;
    const cgltf_accessor* weights = nullptr;
};

PrimitiveInputs FindInputs(const cgltf_primitive& primitive) {
    PrimitiveInputs inputs;
    for (cgltf_size i = 0; i < primitive.attributes_count; ++i) {
        const cgltf_attribute& attribute = primitive.attributes[i];
        switch (attribute.type) {
        case cgltf_attribute_type_position:
            inputs.position = attribute.data;
            break;
        case cgltf_attribute_type_normal:
            inputs.normal = attribute.data;
            break;
        case cgltf_attribute_type_tangent:
            inputs.tangent = attribute.data;
            break;
        case cgltf_attribute_type_texcoord:
            if (attribute.index == 0) {
                inputs.uv0 = attribute.data;
            } else if (attribute.index == 1) {
                inputs.uv1 = attribute.data;
            } else if (attribute.index >= 2 &&
                       static_cast<size_t>(attribute.index) < 2 + kMaxMoreUvSets) {
                inputs.moreUvs[static_cast<size_t>(attribute.index) - 2] = attribute.data;
            }
            break;
        case cgltf_attribute_type_color:
            if (attribute.index == 0) {
                inputs.color = attribute.data;
            }
            break;
        case cgltf_attribute_type_joints:
            inputs.joints = attribute.index == 0 ? attribute.data : inputs.joints;
            break;
        case cgltf_attribute_type_weights:
            inputs.weights = attribute.index == 0 ? attribute.data : inputs.weights;
            break;
        default:
            if (attribute.name && std::strcmp(attribute.name, "_NIGHT_COLOR") == 0) {
                inputs.night = attribute.data;
            }
            break;
        }
    }
    return inputs;
}

template <typename T>
void PadTo(std::vector<T>& values, size_t count, const T& fill) {
    if (values.size() < count) {
        values.resize(count, fill);
    }
}

// Linear RGB becomes sRGB bytes, alpha round(a x 255) (format.md 3.7).
void AppendColors(const cgltf_accessor* accessor, size_t base, std::vector<Color>& out) {
    PadTo(out, base, kWhite);
    for (cgltf_size i = 0; i < accessor->count; ++i) {
        float value[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        cgltf_accessor_read_float(accessor, i, value, 4);
        out.push_back({ToSrgb8(value[0]), ToSrgb8(value[1]), ToSrgb8(value[2]),
                       ToByte(value[3])});
    }
}

void AppendUvs(const cgltf_accessor* accessor, size_t base, std::vector<float>& out) {
    PadTo(out, base * 2, 0.0f);
    for (cgltf_size i = 0; i < accessor->count; ++i) {
        float value[2] = {};
        cgltf_accessor_read_float(accessor, i, value, 2);
        out.push_back(value[0]);
        out.push_back(value[1]);
    }
}

// Tangents are directions: the bake's linear part carries them, and a
// mirroring bake flips the bitangent sign.
void AppendTangents(const cgltf_accessor* accessor, const Mat4& bake, size_t base,
                    std::vector<Tangent>& out) {
    PadTo(out, base, kNoTangent);
    const Vec3 origin = TransformPoint(bake, Vec3{0.0f, 0.0f, 0.0f});
    const float sign = Determinant3(bake) < 0.0f ? -1.0f : 1.0f;
    for (cgltf_size i = 0; i < accessor->count; ++i) {
        float value[4] = {1.0f, 0.0f, 0.0f, 1.0f};
        cgltf_accessor_read_float(accessor, i, value, 4);
        const Vec3 end = TransformPoint(bake, GltfToGta(Vec3{value[0], value[1], value[2]}));
        Vec3 direction = {end.x - origin.x, end.y - origin.y, end.z - origin.z};
        const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y +
                                       direction.z * direction.z);
        if (length > 0.0f) {
            direction = {direction.x / length, direction.y / length, direction.z / length};
        }
        out.push_back({direction.x, direction.y, direction.z, value[3] < 0.0f ? -sign : sign});
    }
}

// A vertex without skin data is bound to the first joint.
constexpr std::array<uint8_t, 4> kNoJoints = {0, 0, 0, 0};
constexpr std::array<float, 4> kFirstJointOnly = {1.0f, 0.0f, 0.0f, 0.0f};

void AppendSkin(const PrimitiveInputs& inputs, size_t base, MeshData& out) {
    PadTo(out.joints, base, kNoJoints);
    PadTo(out.weights, base, kFirstJointOnly);
    for (cgltf_size i = 0; i < inputs.joints->count; ++i) {
        cgltf_uint joints[4] = {};
        std::array<float, 4> weights = {};
        cgltf_accessor_read_uint(inputs.joints, i, joints, 4);
        cgltf_accessor_read_float(inputs.weights, i, weights.data(), 4);
        out.joints.push_back({static_cast<uint8_t>(joints[0]), static_cast<uint8_t>(joints[1]),
                              static_cast<uint8_t>(joints[2]), static_cast<uint8_t>(joints[3])});
        out.weights.push_back(weights);
    }
}

void AppendVertices(const PrimitiveInputs& inputs, const Mat4& bake, size_t base, MeshData& out) {
    const Mat4 normalMatrix = NormalMatrix(bake);
    for (cgltf_size i = 0; i < inputs.position->count; ++i) {
        Vec3 position = {};
        cgltf_accessor_read_float(inputs.position, i, &position.x, 3);
        out.positions.push_back(TransformPoint(bake, GltfToGta(position)));
    }
    if (inputs.normal) {
        PadTo(out.normals, base, Vec3{0.0f, 0.0f, 1.0f});
        for (cgltf_size i = 0; i < inputs.normal->count; ++i) {
            Vec3 normal = {};
            cgltf_accessor_read_float(inputs.normal, i, &normal.x, 3);
            out.normals.push_back(TransformNormal(normalMatrix, GltfToGta(normal)));
        }
    }
    if (inputs.uv0) {
        AppendUvs(inputs.uv0, base, out.uv0);
    }
    if (inputs.uv1) {
        AppendUvs(inputs.uv1, base, out.uv1);
    }
    for (size_t set = 0; set < kMaxMoreUvSets; ++set) {
        if (inputs.moreUvs[set]) {
            out.moreUvs.resize(std::max(out.moreUvs.size(), set + 1));
            AppendUvs(inputs.moreUvs[set], base, out.moreUvs[set]);
        }
    }
    if (inputs.color) {
        AppendColors(inputs.color, base, out.colors);
    }
    if (inputs.night) {
        AppendColors(inputs.night, base, out.nightColors);
    }
    if (inputs.tangent) {
        AppendTangents(inputs.tangent, bake, base, out.tangents);
    }
    if (inputs.joints && inputs.weights) {
        AppendSkin(inputs, base, out);
    }
}

// Every primitive is a material slot of its own, as every RW material of a
// geometry is a primitive in the converted glb, even when two share one glTF
// material.
uint32_t MaterialSlot(const cgltf_material* material, MeshData& out) {
    out.materials.push_back(material);
    return static_cast<uint32_t>(out.materials.size() - 1);
}

// Converts list, strip and fan index sequences into triangles. A mirrored
// bake transform turns the faces inside out, so their winding is reversed.
void AppendTriangles(const cgltf_primitive& primitive, size_t base, size_t vertexCount,
                     bool mirrored, uint32_t material, MeshData& out) {
    std::vector<uint32_t> indices;
    if (primitive.indices) {
        indices.resize(primitive.indices->count);
        for (cgltf_size i = 0; i < primitive.indices->count; ++i) {
            indices[i] = static_cast<uint32_t>(cgltf_accessor_read_index(primitive.indices, i));
        }
    } else {
        indices.resize(vertexCount);
        for (size_t i = 0; i < vertexCount; ++i) {
            indices[i] = static_cast<uint32_t>(i);
        }
    }

    auto emit = [&](uint32_t a, uint32_t b, uint32_t c) {
        if (a >= vertexCount || b >= vertexCount || c >= vertexCount) {
            return;
        }
        if (mirrored) {
            std::swap(b, c);
        }
        const uint32_t offset = static_cast<uint32_t>(base);
        out.triangles.push_back({{a + offset, b + offset, c + offset}, material});
    };

    if (primitive.type == cgltf_primitive_type_triangles) {
        for (size_t i = 0; i + 2 < indices.size(); i += 3) {
            emit(indices[i], indices[i + 1], indices[i + 2]);
        }
    } else if (primitive.type == cgltf_primitive_type_triangle_strip) {
        for (size_t i = 0; i + 2 < indices.size(); ++i) {
            if (i % 2 == 0) {
                emit(indices[i], indices[i + 1], indices[i + 2]);
            } else {
                emit(indices[i + 1], indices[i], indices[i + 2]);
            }
        }
    } else {
        for (size_t i = 1; i + 1 < indices.size(); ++i) {
            emit(indices[0], indices[i], indices[i + 1]);
        }
    }
}

}  // namespace

bool AppendMesh(const GltfDocument& document, const cgltf_mesh* mesh, const Mat4& bake,
                MeshData& out, std::string& error) {
    const MeshExtras& extras = document.Mesh(mesh);
    out.normalsWanted = out.normalsWanted && extras.normals;
    out.lit = out.lit && extras.lit;
    const bool mirrored = Determinant3(bake) < 0.0f;
    // Primitives that read the same accessors share one copy of the vertices.
    std::map<std::vector<const cgltf_accessor*>, size_t> shared;

    for (cgltf_size p = 0; p < mesh->primitives_count; ++p) {
        const cgltf_primitive& primitive = mesh->primitives[p];
        if (primitive.type != cgltf_primitive_type_triangles &&
            primitive.type != cgltf_primitive_type_triangle_strip &&
            primitive.type != cgltf_primitive_type_triangle_fan) {
            error = "mesh " + std::string(mesh->name ? mesh->name : "") +
                    " has a point or line primitive";
            return false;
        }
        const PrimitiveInputs inputs = FindInputs(primitive);
        if (!inputs.position) {
            error = "mesh " + std::string(mesh->name ? mesh->name : "") + " has no POSITION";
            return false;
        }
        // One linear u8 step near black spans up to 13 sRGB steps.
        for (const cgltf_accessor* colours : {inputs.color, inputs.night}) {
            if (colours && colours->component_type == cgltf_component_type_r_8u) {
                error = "mesh " + std::string(mesh->name ? mesh->name : "") +
                        " stores vertex colours as u8";
                return false;
            }
        }
        std::vector<const cgltf_accessor*> key = {inputs.position, inputs.normal, inputs.uv0,
                                                  inputs.uv1,     inputs.color,  inputs.night,
                                                  inputs.joints,  inputs.weights,
                                                  inputs.tangent};
        key.insert(key.end(), inputs.moreUvs.begin(), inputs.moreUvs.end());
        const auto found = shared.find(key);
        const size_t base = found != shared.end() ? found->second : out.positions.size();
        if (found == shared.end()) {
            shared.emplace(key, base);
            AppendVertices(inputs, bake, base, out);
        }
        AppendTriangles(primitive, base, inputs.position->count, mirrored,
                        MaterialSlot(primitive.material, out), out);
    }

    const size_t count = out.positions.size();
    if (!out.normals.empty()) {
        PadTo(out.normals, count, Vec3{0.0f, 0.0f, 1.0f});
    }
    if (!out.uv0.empty()) {
        PadTo(out.uv0, count * 2, 0.0f);
    }
    if (!out.uv1.empty()) {
        PadTo(out.uv1, count * 2, 0.0f);
    }
    for (std::vector<float>& uvs : out.moreUvs) {
        PadTo(uvs, count * 2, 0.0f);
    }
    if (!out.colors.empty()) {
        PadTo(out.colors, count, kWhite);
    }
    if (!out.nightColors.empty()) {
        PadTo(out.nightColors, count, kWhite);
    }
    if (!out.tangents.empty()) {
        PadTo(out.tangents, count, kNoTangent);
    }
    if (!out.joints.empty()) {
        PadTo(out.joints, count, kNoJoints);
        PadTo(out.weights, count, kFirstJointOnly);
    }
    return true;
}

namespace {

template <typename T>
void AppendBytes(std::string& key, const std::vector<T>& values, size_t index, size_t width) {
    if (!values.empty()) {
        key.append(reinterpret_cast<const char*>(&values[index * width]), sizeof(T) * width);
    }
}

template <typename T>
void Compact(std::vector<T>& values, const std::vector<uint32_t>& kept, size_t width) {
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

}  // namespace

void WeldVertices(MeshData& mesh) {
    std::map<std::string, uint32_t> seen;
    std::vector<uint32_t> remap(mesh.positions.size());
    std::vector<uint32_t> kept;
    for (size_t i = 0; i < mesh.positions.size(); ++i) {
        std::string key;
        AppendBytes(key, mesh.positions, i, 1);
        AppendBytes(key, mesh.normals, i, 1);
        AppendBytes(key, mesh.uv0, i, 2);
        AppendBytes(key, mesh.uv1, i, 2);
        for (const std::vector<float>& uvs : mesh.moreUvs) {
            AppendBytes(key, uvs, i, 2);
        }
        AppendBytes(key, mesh.colors, i, 1);
        AppendBytes(key, mesh.nightColors, i, 1);
        AppendBytes(key, mesh.tangents, i, 1);
        AppendBytes(key, mesh.joints, i, 1);
        AppendBytes(key, mesh.weights, i, 1);
        const auto inserted = seen.emplace(key, static_cast<uint32_t>(kept.size()));
        if (inserted.second) {
            kept.push_back(static_cast<uint32_t>(i));
        }
        remap[i] = inserted.first->second;
    }
    for (Triangle& triangle : mesh.triangles) {
        for (uint32_t& vertex : triangle.vertices) {
            vertex = remap[vertex];
        }
    }
    Compact(mesh.positions, kept, 1);
    Compact(mesh.normals, kept, 1);
    Compact(mesh.uv0, kept, 2);
    Compact(mesh.uv1, kept, 2);
    for (std::vector<float>& uvs : mesh.moreUvs) {
        Compact(uvs, kept, 2);
    }
    Compact(mesh.colors, kept, 1);
    Compact(mesh.nightColors, kept, 1);
    Compact(mesh.tangents, kept, 1);
    Compact(mesh.joints, kept, 1);
    Compact(mesh.weights, kept, 1);
}

}  // namespace model
