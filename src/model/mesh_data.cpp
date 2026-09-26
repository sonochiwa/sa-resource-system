#include "model/mesh_data.h"

#include "model/colour_space.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace model {
namespace {

constexpr Color kWhite = {255, 255, 255, 255};

struct PrimitiveInputs {
    const cgltf_accessor* position = nullptr;
    const cgltf_accessor* normal = nullptr;
    const cgltf_accessor* uv0 = nullptr;
    const cgltf_accessor* uv1 = nullptr;
    const cgltf_accessor* color = nullptr;
    const cgltf_accessor* night = nullptr;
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
        case cgltf_attribute_type_texcoord:
            if (attribute.index == 0) {
                inputs.uv0 = attribute.data;
            } else if (attribute.index == 1) {
                inputs.uv1 = attribute.data;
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
    if (inputs.color) {
        AppendColors(inputs.color, base, out.colors);
    }
    if (inputs.night) {
        AppendColors(inputs.night, base, out.nightColors);
    }
    if (inputs.joints && inputs.weights) {
        AppendSkin(inputs, base, out);
    }
}

uint32_t MaterialSlot(const cgltf_material* material, MeshData& out) {
    const auto found = std::find(out.materials.begin(), out.materials.end(), material);
    if (found != out.materials.end()) {
        return static_cast<uint32_t>(found - out.materials.begin());
    }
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
        const std::vector<const cgltf_accessor*> key = {inputs.position, inputs.normal, inputs.uv0,
                                                        inputs.uv1,     inputs.color,  inputs.night,
                                                        inputs.joints,  inputs.weights};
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
    if (!out.colors.empty()) {
        PadTo(out.colors, count, kWhite);
    }
    if (!out.nightColors.empty()) {
        PadTo(out.nightColors, count, kWhite);
    }
    if (!out.joints.empty()) {
        PadTo(out.joints, count, kNoJoints);
        PadTo(out.weights, count, kFirstJointOnly);
    }
    return true;
}

}  // namespace model
