#include "converter/verify/clothes_glb.h"

#include "converter/convert/colour_space.h"
#include "converter/gltf/glb_reader.h"
#include "converter/json_reader.h"
#include "converter/verify/glb_parts.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace verify {

namespace {

constexpr uint32_t kMissing = UINT32_MAX;

struct PrimitiveData {
    std::vector<float> positions;
    std::vector<float> normals;
    std::array<std::vector<float>, 2> texCoords;
    std::vector<float> joints;
    std::vector<float> weights;
    std::vector<float> vertexIds;
    size_t count = 0;
};

const cgltf_accessor* Attribute(const cgltf_primitive& primitive, cgltf_attribute_type type,
                                int index, const char* name) {
    for (cgltf_size i = 0; i < primitive.attributes_count; ++i) {
        const cgltf_attribute& attribute = primitive.attributes[i];
        if (name != nullptr ? (attribute.name && std::strcmp(attribute.name, name) == 0)
                            : (attribute.type == type && attribute.index == index)) {
            return attribute.data;
        }
    }
    return nullptr;
}

std::vector<float> Floats(const cgltf_accessor* accessor, size_t expected) {
    if (accessor == nullptr) {
        return {};
    }
    size_t components = 0;
    std::vector<float> values = gltf::ReadFloats(accessor, components);
    return components == expected ? values : std::vector<float>();
}

PrimitiveData ReadPrimitive(const cgltf_primitive& primitive) {
    PrimitiveData data;
    data.positions = Floats(Attribute(primitive, cgltf_attribute_type_position, 0, nullptr), 3);
    data.normals = Floats(Attribute(primitive, cgltf_attribute_type_normal, 0, nullptr), 3);
    for (int set = 0; set < 2; ++set) {
        data.texCoords[static_cast<size_t>(set)] =
            Floats(Attribute(primitive, cgltf_attribute_type_texcoord, set, nullptr), 2);
    }
    data.joints = Floats(Attribute(primitive, cgltf_attribute_type_joints, 0, nullptr), 4);
    data.weights = Floats(Attribute(primitive, cgltf_attribute_type_weights, 0, nullptr), 4);
    data.vertexIds = Floats(Attribute(primitive, cgltf_attribute_type_custom, 0, "_VERTEX_ID"), 1);
    data.count = data.positions.size() / 3;
    return data;
}

class ShapeReader {
public:
    ShapeReader(ClothesShape& target, std::vector<std::string>& problemList, std::string label)
        : shape(target), problems(problemList), name(std::move(label)) {}

    bool Read(const cgltf_mesh& mesh) {
        std::map<const cgltf_accessor*, uint32_t> shared;
        for (cgltf_size p = 0; p < mesh.primitives_count; ++p) {
            const cgltf_primitive& primitive = mesh.primitives[p];
            if (primitive.type != cgltf_primitive_type_triangles || !primitive.indices) {
                problems.push_back(name + ": primitive " + std::to_string(p) +
                                   " is not an indexed triangle list");
                return false;
            }
            const PrimitiveData data = ReadPrimitive(primitive);
            if (data.count == 0) {
                problems.push_back(name + ": primitive " + std::to_string(p) + " has no POSITION");
                return false;
            }
            shape.vertexIds = shape.vertexIds || !data.vertexIds.empty();
            const cgltf_accessor* position =
                Attribute(primitive, cgltf_attribute_type_position, 0, nullptr);
            const auto found = shared.find(position);
            const bool stored = found != shared.end();
            const uint32_t base = stored ? found->second : next;
            if (!stored) {
                shared.emplace(position, next);
                next += static_cast<uint32_t>(data.count);
            }
            std::vector<uint32_t> ids(data.count);
            for (size_t v = 0; v < data.count; ++v) {
                ids[v] = data.vertexIds.size() == data.count
                             ? static_cast<uint32_t>(data.vertexIds[v])
                             : base + static_cast<uint32_t>(v);
                if (!stored) {
                    Store(data, v, ids[v]);
                }
            }
            for (uint32_t index : gltf::ReadIndices(primitive.indices)) {
                corners.push_back(index < ids.size() ? ids[index] : kMissing);
            }
            for (size_t t = 0; t + 2 < corners.size(); t += 3) {
                shape.triangles.push_back({corners[t], corners[t + 1], corners[t + 2]});
                shape.triangleMaterials.push_back(static_cast<uint32_t>(p));
            }
            corners.clear();
        }
        shape.primitives = mesh.primitives_count;
        return Finish();
    }

private:
    template <size_t N, typename T>
    void Put(std::vector<std::array<T, N>>& target, const std::vector<float>& source, size_t v,
             uint32_t id) {
        if (source.empty()) {
            return;
        }
        std::array<T, N> value{};
        for (size_t i = 0; i < N; ++i) {
            value[i] = static_cast<T>(source[v * N + i]);
        }
        if (target.size() <= id) {
            target.resize(id + 1);
        }
        if (filled.size() <= id || !filled[id]) {
            target[id] = value;
            return;
        }
        for (size_t i = 0; i < N; ++i) {
            const float delta = std::fabs(static_cast<float>(target[id][i]) -
                                          static_cast<float>(value[i]));
            conflict = conflict || delta != 0.0f;
            shape.copyDelta = std::max(shape.copyDelta, delta);
        }
    }

    void Store(const PrimitiveData& data, size_t v, uint32_t id) {
        const bool repeated = filled.size() > id && filled[id];
        conflict = false;
        const std::array<float, 3> gta = convert::GltfToGta(
            data.positions[v * 3], data.positions[v * 3 + 1], data.positions[v * 3 + 2]);
        Put<3>(shape.positions, {gta[0], gta[1], gta[2]}, 0, id);
        if (!data.normals.empty()) {
            const std::array<float, 3> normal = convert::GltfToGta(
                data.normals[v * 3], data.normals[v * 3 + 1], data.normals[v * 3 + 2]);
            Put<3>(shape.normals, {normal[0], normal[1], normal[2]}, 0, id);
        }
        Put<2>(shape.texCoords[0], data.texCoords[0], v, id);
        Put<2>(shape.texCoords[1], data.texCoords[1], v, id);
        Put<4>(shape.joints, data.joints, v, id);
        Put<4>(shape.weights, data.weights, v, id);
        if (filled.size() <= id) {
            filled.resize(id + 1, false);
        }
        filled[id] = true;
        shape.copies += repeated ? 1 : 0;
        shape.conflicts += conflict ? 1 : 0;
    }

    bool Finish() {
        for (size_t id = 0; id < filled.size(); ++id) {
            if (!filled[id]) {
                problems.push_back(name + ": _VERTEX_ID " + std::to_string(id) + " is missing");
                return false;
            }
        }
        for (const std::array<uint32_t, 3>& triangle : shape.triangles) {
            for (uint32_t corner : triangle) {
                if (corner == kMissing || corner >= filled.size()) {
                    problems.push_back(name + ": an index points outside the vertices");
                    return false;
                }
            }
        }

        const size_t count = filled.size();
        const bool sized = shape.positions.size() == count &&
                           (shape.normals.empty() || shape.normals.size() == count) &&
                           (shape.joints.empty() || shape.joints.size() == count) &&
                           (shape.weights.empty() || shape.weights.size() == count);
        if (!sized) {
            problems.push_back(name + ": attributes are missing on some primitives");
        }
        return sized;
    }

    ClothesShape& shape;
    std::vector<std::string>& problems;
    std::string name;
    std::vector<bool> filled;
    std::vector<uint32_t> corners;
    uint32_t next = 0;
    bool conflict = false;
};

ClothesMaterial ReadMaterial(const cgltf_material* material) {
    ClothesMaterial result;
    if (material == nullptr) {
        result.colour = {255, 255, 255, 255};
        return result;
    }
    const float* factor = material->pbr_metallic_roughness.base_color_factor;
    for (size_t i = 0; i < 3; ++i) {
        result.colour[i] = convert::ToSrgb8(factor[i]);
    }
    result.colour[3] = static_cast<uint8_t>(std::lround(factor[3] * 255.0f));
    result.textured = material->pbr_metallic_roughness.base_color_texture.texture != nullptr;
    JsonValue storage;
    if (const JsonValue* gtasa = ReadGtasaExtras(material->extras, storage)) {
        if (const JsonValue* surface = gtasa->Find("surfaceProperties")) {
            result.ambient = static_cast<float>(surface->NumberOr("ambient", 1.0));
            result.diffuse = static_cast<float>(surface->NumberOr("diffuse", 1.0));
            result.specular = static_cast<float>(surface->NumberOr("specular", 1.0));
        }
        if (const JsonValue* reflection = gtasa->Find("reflection")) {
            result.reflection = true;
            const JsonValue* scale = reflection->Find("scale");
            const JsonValue* trans = reflection->Find("transScale");
            for (size_t i = 0; i < 2; ++i) {
                result.reflectionValues[i] = scale && scale->items.size() == 2
                                                 ? static_cast<float>(scale->items[i].number)
                                                 : 1.0f;
                result.reflectionValues[2 + i] =
                    trans && trans->items.size() == 2 ? static_cast<float>(trans->items[i].number)
                                                      : 1.0f;
            }
            result.reflectionValues[4] = static_cast<float>(reflection->NumberOr("shininess", 0.0));
        }
    }
    return result;
}

convert::Matrix4 WorldGta(const cgltf_node* node) {
    float values[16] = {};
    cgltf_node_transform_world(node, values);
    convert::Matrix4 matrix;
    for (size_t i = 0; i < 16; ++i) {
        matrix.m[i] = values[i];
    }
    return convert::GltfToGta(matrix);
}

const cgltf_node* FindRoot(const cgltf_data& data) {
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(data.nodes[i].extras, storage);
        if (gtasa && gtasa->StringOr("role", "") == "root") {
            return &data.nodes[i];
        }
    }
    return nullptr;
}

void ReadBindChange(const cgltf_data& data, const cgltf_skin& skin, ClothesGlb& glb) {
    const cgltf_node* root = FindRoot(data);
    for (size_t j = 0; j < glb.parents.size(); ++j) {
        if (glb.parents[j] >= 0) {
            continue;
        }
        const convert::Matrix4 toRoot =
            root ? convert::InverseAffine(WorldGta(root)) : convert::Matrix4();
        glb.bindChange = convert::Multiply(convert::Multiply(toRoot, WorldGta(skin.joints[j])),
                                           glb.inverseBinds[j]);
        return;
    }
}

void ReadSkin(const cgltf_skin& skin, ClothesGlb& glb, std::vector<std::string>& problems) {
    for (cgltf_size j = 0; j < skin.joints_count; ++j) {
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(skin.joints[j]->extras, storage);
        glb.boneIds.push_back(gtasa ? static_cast<int32_t>(gtasa->NumberOr("boneId", -1.0)) : -1);
        int parent = -1;
        for (const cgltf_node* node = skin.joints[j]->parent; node && parent < 0;
             node = node->parent) {
            for (cgltf_size k = 0; k < skin.joints_count; ++k) {
                parent = skin.joints[k] == node ? static_cast<int>(k) : parent;
            }
        }
        glb.parents.push_back(parent);
        convert::Matrix4 matrix;
        if (skin.inverse_bind_matrices) {
            float values[16] = {};
            cgltf_accessor_read_float(skin.inverse_bind_matrices, j, values, 16);
            for (size_t i = 0; i < 16; ++i) {
                matrix.m[i] = values[i];
            }
        }
        glb.inverseBinds.push_back(convert::GltfToGta(matrix));
    }
    if (glb.boneIds.empty() || glb.boneIds.front() < 0) {
        problems.push_back("the skin has no joints or a joint without boneId");
    }
}

}

bool ReadClothesGlb(const std::filesystem::path& path, ClothesGlb& glb,
                    std::vector<std::string>& problems, std::string& error) {
    gltf::LoadedGlb file;
    if (!file.Load(path, error)) {
        return false;
    }
    const cgltf_data* data = file.Data();
    std::array<const cgltf_node*, convert::kShapeCount> nodes{};
    for (cgltf_size i = 0; i < data->nodes_count; ++i) {
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(data->nodes[i].extras, storage);
        const std::string shape = gtasa ? gtasa->StringOr("bodyShape", "") : std::string();
        for (size_t s = 0; s < convert::kShapeCount; ++s) {
            if (shape != convert::kBodyShapeNames[s]) {
                continue;
            }
            if (nodes[s] || !data->nodes[i].mesh || !data->nodes[i].skin) {
                problems.push_back(shape + ": repeated, or not a skinned mesh node");
            }
            nodes[s] = &data->nodes[i];
        }
    }
    for (size_t s = 0; s < convert::kShapeCount; ++s) {
        if (!nodes[s] || !nodes[s]->mesh || !nodes[s]->skin) {
            problems.push_back(std::string("no skinned mesh node with bodyShape ") +
                               convert::kBodyShapeNames[s]);
            return true;
        }
        ShapeReader reader(glb.shapes[s], problems, convert::kBodyShapeNames[s]);
        if (!reader.Read(*nodes[s]->mesh)) {
            return true;
        }
    }
    ReadSkin(*nodes[convert::kShapeNormal]->skin, glb, problems);
    ReadBindChange(*data, *nodes[convert::kShapeNormal]->skin, glb);
    const cgltf_mesh& normal = *nodes[convert::kShapeNormal]->mesh;
    for (cgltf_size p = 0; p < normal.primitives_count; ++p) {
        glb.materials.push_back(ReadMaterial(normal.primitives[p].material));
    }
    return true;
}

}
