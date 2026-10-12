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

// Linear RGB becomes sRGB bytes, alpha round(a x 255) (format.md 5.7).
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

bool AppendSkin(const PrimitiveInputs& inputs, size_t base, MeshData& out, std::string& error) {
    PadTo(out.joints, base, kNoJoints);
    PadTo(out.weights, base, kFirstJointOnly);
    for (cgltf_size i = 0; i < inputs.joints->count; ++i) {
        cgltf_uint joints[4] = {};
        std::array<float, 4> weights = {};
        if (!cgltf_accessor_read_uint(inputs.joints, i, joints, 4) ||
            !cgltf_accessor_read_float(inputs.weights, i, weights.data(), 4)) {
            error = "JOINTS_0 or WEIGHTS_0 vertex " + std::to_string(i) + " cannot be read";
            return false;
        }
        for (const cgltf_uint joint : joints) {
            if (joint > UINT8_MAX) {
                error = "JOINTS_0 vertex " + std::to_string(i) + " names joint " +
                        std::to_string(joint) + ", which cannot fit in an engine byte";
                return false;
            }
        }
        out.joints.push_back({static_cast<uint8_t>(joints[0]), static_cast<uint8_t>(joints[1]),
                              static_cast<uint8_t>(joints[2]), static_cast<uint8_t>(joints[3])});
        out.weights.push_back(weights);
    }
    return true;
}

// By value: an axis change of the identity holds negative zeros.
bool IsIdentity(const Mat4& a) {
    const Mat4 identity = Identity();
    return std::equal(std::begin(a.m), std::end(a.m), std::begin(identity.m));
}

// Vertices of a mesh on its own frame keep their stored values bit for bit,
// normals included; arithmetic with an identity matrix would still turn
// -0 into +0. A bake moves positions, and normals by its inverse transpose,
// made unit length again.
bool AppendVertices(const PrimitiveInputs& inputs, const Mat4& bake, size_t base, MeshData& out,
                    std::string& error) {
    const bool moved = !IsIdentity(bake);
    const Mat4 normalMatrix = NormalMatrix(bake);
    for (cgltf_size i = 0; i < inputs.position->count; ++i) {
        Vec3 position = {};
        if (!cgltf_accessor_read_float(inputs.position, i, &position.x, 3)) {
            error = "POSITION vertex " + std::to_string(i) + " cannot be read";
            return false;
        }
        const Vec3 gta = GltfToGta(position);
        const Vec3 stored = moved ? TransformPoint(bake, gta) : gta;
        if (!std::isfinite(stored.x) || !std::isfinite(stored.y) || !std::isfinite(stored.z)) {
            error = "POSITION vertex " + std::to_string(i) +
                    " is not finite after applying its node transform";
            return false;
        }
        out.positions.push_back(stored);
    }
    if (inputs.normal) {
        PadTo(out.normals, base, Vec3{0.0f, 0.0f, 1.0f});
        for (cgltf_size i = 0; i < inputs.normal->count; ++i) {
            Vec3 normal = {};
            cgltf_accessor_read_float(inputs.normal, i, &normal.x, 3);
            const Vec3 gta = GltfToGta(normal);
            out.normals.push_back(moved ? TransformNormal(normalMatrix, gta) : gta);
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
        return AppendSkin(inputs, base, out, error);
    }
    return true;
}

// Every primitive is a material slot of its own, as every RW material of a
// geometry is a primitive in the converted glb, even when two share one glTF
// material.
uint32_t MaterialSlot(const cgltf_material* material, MeshData& out) {
    out.materials.push_back(material);
    return static_cast<uint32_t>(out.materials.size() - 1);
}

// Attributes a later primitive lacks get their defaults up to the vertex count.
void PadAttributes(MeshData& out) {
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
}

// Moves the materials of the mesh's primitives, appended from `first` in
// primitive order, to the material list positions materialSlots gives them;
// the primitives keep their order.
void PlaceMaterials(const std::vector<int>& slots, size_t first, size_t firstPart,
                    size_t firstTriangle, MeshData& out) {
    std::vector<const cgltf_material*> placed(slots.size());
    for (size_t p = 0; p < slots.size(); ++p) {
        placed[static_cast<size_t>(slots[p])] = out.materials[first + p];
    }
    std::copy(placed.begin(), placed.end(), out.materials.begin() + first);
    const auto moved = [&](uint32_t material) {
        return static_cast<uint32_t>(first + slots[material - first]);
    };
    for (size_t i = firstPart; i < out.parts.size(); ++i) {
        out.parts[i].material = moved(out.parts[i].material);
    }
    for (size_t i = firstTriangle; i < out.triangles.size(); ++i) {
        out.triangles[i].material = moved(out.triangles[i].material);
    }
}

void AppendList(const std::vector<Triangle>& triangles, std::vector<uint32_t>& indices) {
    for (const Triangle& triangle : triangles) {
        indices.insert(indices.end(), std::begin(triangle.vertices), std::end(triangle.vertices));
    }
}

// The primitive becomes one engine mesh with its indices as stored: a list
// stays a list and a strip a strip, as the engine draws them (format.md 5.5);
// a fan becomes the list of its triangles. A mirrored bake turns the faces
// inside out, so their winding is reversed, which leaves a strip a list.
bool AppendPart(const cgltf_primitive& primitive, size_t base, size_t vertexCount, bool mirrored,
                uint32_t material, MeshData& out, std::string& error) {
    std::vector<uint32_t> indices(primitive.indices ? primitive.indices->count : vertexCount);
    for (size_t i = 0; i < indices.size(); ++i) {
        indices[i] = primitive.indices
                         ? static_cast<uint32_t>(cgltf_accessor_read_index(primitive.indices, i))
                         : static_cast<uint32_t>(i);
        if (indices[i] >= vertexCount) {
            error = "an index past the vertices of its primitive";
            return false;
        }
        indices[i] += static_cast<uint32_t>(base);
    }
    MeshPart part;
    part.material = material;
    if (primitive.type == cgltf_primitive_type_triangles) {
        part.indices.assign(indices.begin(), indices.begin() + indices.size() / 3 * 3);
    } else if (primitive.type == cgltf_primitive_type_triangle_strip) {
        part.strip = true;
        part.indices = std::move(indices);
    } else {
        for (size_t i = 1; i + 1 < indices.size(); ++i) {
            part.indices.insert(part.indices.end(), {indices[0], indices[i], indices[i + 1]});
        }
    }
    if (mirrored) {
        std::vector<Triangle> triangles = PartTriangles(part);
        for (Triangle& triangle : triangles) {
            std::swap(triangle.vertices[1], triangle.vertices[2]);
        }
        part.strip = false;
        part.indices.clear();
        AppendList(triangles, part.indices);
    }
    const std::vector<Triangle> triangles = PartTriangles(part);
    out.triangles.insert(out.triangles.end(), triangles.begin(), triangles.end());
    out.parts.push_back(std::move(part));
    return true;
}

}  // namespace

bool AppendMesh(const GltfDocument& document, const cgltf_mesh* mesh, const Mat4& bake,
                MeshData& out, std::string& error) {
    const MeshExtras& extras = document.Mesh(mesh);
    out.normalsWanted = out.normalsWanted && extras.normals;
    out.lit = out.lit && extras.lit;
    if (out.usedJoints.empty()) {
        out.usedJoints = extras.usedJoints;
    }
    const bool mirrored = Determinant3(bake) < 0.0f;
    if (!extras.materialSlots.empty() &&
        !IsSlotPermutation(extras.materialSlots, mesh->primitives_count)) {
        error = "mesh " + std::string(mesh->name ? mesh->name : "") +
                ": materialSlots does not give each primitive its own slot";
        return false;
    }
    const size_t firstMaterial = out.materials.size();
    const size_t firstPart = out.parts.size();
    const size_t firstTriangle = out.triangles.size();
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
            if (!AppendVertices(inputs, bake, base, out, error)) {
                error = "mesh " + std::string(mesh->name ? mesh->name : "") +
                        ": primitive " + std::to_string(p) + ": " + error;
                return false;
            }
        }
        if (!AppendPart(primitive, base, inputs.position->count, mirrored,
                        MaterialSlot(primitive.material, out), out, error)) {
            error = "mesh " + std::string(mesh->name ? mesh->name : "") + ": " + error;
            return false;
        }
    }
    if (!extras.materialSlots.empty()) {
        PlaceMaterials(extras.materialSlots, firstMaterial, firstPart, firstTriangle, out);
    }

    PadAttributes(out);
    return true;
}

std::vector<Triangle> PartTriangles(const MeshPart& part) {
    std::vector<Triangle> triangles;
    const std::vector<uint32_t>& v = part.indices;
    if (!part.strip) {
        for (size_t i = 0; i + 2 < v.size(); i += 3) {
            triangles.push_back({{v[i], v[i + 1], v[i + 2]}, part.material});
        }
        return triangles;
    }
    for (size_t i = 0; i + 2 < v.size(); ++i) {
        if (v[i] == v[i + 1] || v[i + 1] == v[i + 2] || v[i] == v[i + 2]) {
            continue;
        }
        const size_t odd = i % 2;
        triangles.push_back({{v[i], v[i + 1 + odd], v[i + 2 - odd]}, part.material});
    }
    return triangles;
}

std::vector<Triangle> TrianglesOfParts(const std::vector<MeshPart>& parts) {
    std::vector<Triangle> triangles;
    for (const MeshPart& part : parts) {
        const std::vector<Triangle> more = PartTriangles(part);
        triangles.insert(triangles.end(), more.begin(), more.end());
    }
    return triangles;
}

MeshHeaderPlan PlanMeshHeader(const MeshData& mesh) {
    MeshHeaderPlan plan;
    plan.strips = !mesh.parts.empty() &&
                  std::all_of(mesh.parts.begin(), mesh.parts.end(),
                              [](const MeshPart& part) { return part.strip; });
    for (const MeshPart& part : mesh.parts) {
        // A mesh without a triangle's worth of indices draws nothing, and the
        // instancing would take a strip of fewer than three as negative.
        if (part.indices.size() < 3) {
            continue;
        }
        if (plan.strips || !part.strip) {
            plan.meshes.push_back(part);
            continue;
        }
        MeshPart list;
        list.material = part.material;
        AppendList(PartTriangles(part), list.indices);
        if (!list.indices.empty()) {
            plan.meshes.push_back(std::move(list));
        }
    }
    return plan;
}

}  // namespace model
