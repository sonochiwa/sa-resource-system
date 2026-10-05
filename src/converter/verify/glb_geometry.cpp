#include "converter/verify/glb_parts.h"

#include "converter/convert/colour_space.h"
#include "converter/convert/material_semantics.h"
#include "converter/gltf/glb_reader.h"
#include "model/gltf_document.h"
#include "model/mesh_data.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <cmath>
#include <map>

namespace verify {

namespace {

uint8_t ToByte(float value) {
    const float scaled = std::round(value * 255.0f);
    return static_cast<uint8_t>(scaled < 0.0f ? 0.0f : (scaled > 255.0f ? 255.0f : scaled));
}

const cgltf_attribute* FindAttribute(const cgltf_primitive& primitive, const char* name) {
    for (size_t i = 0; i < primitive.attributes_count; ++i) {
        if (primitive.attributes[i].name != nullptr &&
            std::string(primitive.attributes[i].name) == name) {
            return &primitive.attributes[i];
        }
    }
    return nullptr;
}

std::array<float, 2> ReadFloats2(const float* value) {
    return {value[0], value[1]};
}

// Reads COLOR_0 or _NIGHT_COLOR as bytes: linear RGB to sRGB, alpha
// round(a x 255) (format.md 5.7). u8 storage cannot keep the vanilla bytes.
void ReadColours(const cgltf_attribute* attribute, size_t base, std::vector<VertexState>& vertices,
                 bool night, std::vector<std::string>& problems) {
    if (attribute->data->component_type == cgltf_component_type_r_8u) {
        problems.push_back(std::string(attribute->name) + " stored as u8");
    }
    size_t components = 0;
    const std::vector<float> values = gltf::ReadFloats(attribute->data, components);
    for (size_t i = 0; i < attribute->data->count; ++i) {
        std::array<uint8_t, 4> colour{255, 255, 255, 255};
        for (size_t c = 0; c < components && c < 4; ++c) {
            const float value = values[i * components + c];
            colour[c] = c < 3 ? convert::ToSrgb8(value) : ToByte(value);
        }
        (night ? vertices[base + i].night : vertices[base + i].prelight) = colour;
    }
}

// JOINTS_0 indexes the skin's joints; the loader's bone index of each joint
// comes from boneOfJoint.
void ReadSkin(const cgltf_attribute* joints, const cgltf_attribute* weights, size_t base,
              const std::vector<int>& boneOfJoint, std::vector<VertexState>& vertices,
              std::vector<std::string>& problems) {
    size_t jointComponents = 0;
    size_t weightComponents = 0;
    const std::vector<float> jointValues = gltf::ReadFloats(joints->data, jointComponents);
    const std::vector<float> weightValues = gltf::ReadFloats(weights->data, weightComponents);
    if (jointComponents != 4 || weightComponents != 4 ||
        joints->data->count != weights->data->count) {
        problems.push_back("JOINTS_0 and WEIGHTS_0 are not two VEC4 accessors of equal length");
        return;
    }
    for (size_t i = 0; i < joints->data->count; ++i) {
        std::array<uint8_t, 4> bones{};
        std::array<float, 4> influence{};
        for (size_t c = 0; c < 4; ++c) {
            const size_t joint = static_cast<size_t>(jointValues[i * 4 + c]);
            influence[c] = weightValues[i * 4 + c];
            if (joint >= boneOfJoint.size()) {
                problems.push_back("JOINTS_0 names joint " + std::to_string(joint) +
                                   " outside the skin");
                return;
            }
            bones[c] = static_cast<uint8_t>(boneOfJoint[joint]);
        }
        SetSkin(vertices[base + i], bones, influence);
    }
}

void ReadVertices(const cgltf_primitive& primitive, size_t base,
                  const std::vector<int>& boneOfJoint, std::vector<VertexState>& vertices,
                  std::vector<std::string>& problems) {
    const cgltf_attribute* position = FindAttribute(primitive, "POSITION");
    size_t components = 0;
    const std::vector<float> positions = gltf::ReadFloats(position->data, components);
    vertices.resize(base + position->data->count);
    for (size_t i = 0; i < position->data->count; ++i) {
        vertices[base + i].position =
            convert::GltfToGta(positions[i * 3], positions[i * 3 + 1], positions[i * 3 + 2]);
    }
    if (const cgltf_attribute* normal = FindAttribute(primitive, "NORMAL")) {
        const std::vector<float> normals = gltf::ReadFloats(normal->data, components);
        for (size_t i = 0; i < normal->data->count; ++i) {
            vertices[base + i].normal =
                convert::GltfToGta(normals[i * 3], normals[i * 3 + 1], normals[i * 3 + 2]);
        }
    }
    for (size_t set = 0; set < VertexState{}.texCoords.size(); ++set) {
        const std::string name = "TEXCOORD_" + std::to_string(set);
        if (const cgltf_attribute* uv = FindAttribute(primitive, name.c_str())) {
            const std::vector<float> values = gltf::ReadFloats(uv->data, components);
            for (size_t i = 0; i < uv->data->count; ++i) {
                vertices[base + i].texCoords[set] = ReadFloats2(&values[i * 2]);
            }
        }
    }
    if (const cgltf_attribute* colour = FindAttribute(primitive, "COLOR_0")) {
        ReadColours(colour, base, vertices, false, problems);
    }
    if (const cgltf_attribute* night = FindAttribute(primitive, "_NIGHT_COLOR")) {
        ReadColours(night, base, vertices, true, problems);
    }
    const cgltf_attribute* joints = FindAttribute(primitive, "JOINTS_0");
    const cgltf_attribute* weights = FindAttribute(primitive, "WEIGHTS_0");
    if (joints != nullptr && weights != nullptr && !boneOfJoint.empty()) {
        ReadSkin(joints, weights, base, boneOfJoint, vertices, problems);
    }
}

std::array<float, 2> ReadVec2(const JsonValue* value, std::array<float, 2> fallback) {
    if (value == nullptr || !value->IsArray() || value->items.size() != 2) {
        return fallback;
    }
    return {static_cast<float>(value->items[0].number), static_cast<float>(value->items[1].number)};
}

void ReadReflection(const JsonValue& value, MaterialState& material) {
    const std::array<float, 2> scale = ReadVec2(value.Find("scale"), {1.0f, 1.0f});
    const std::array<float, 2> offset = ReadVec2(value.Find("transScale"), {1.0f, 1.0f});
    material.reflectionValues = {scale[0], scale[1], offset[0], offset[1],
                                 static_cast<float>(value.NumberOr("shininess", 0.0))};
}

void ReadEnvMap(const JsonValue& env, MaterialState& material) {
    material.envMap = true;
    material.envTexture = model::TextureRefName(env.StringOr("texture", ""));
    material.envCoefficient = static_cast<float>(env.NumberOr("coefficient", 1.0));
    material.envFramebufferAlpha = env.BoolOr("framebufferAlpha", false);
    material.reflection = env.Find("scale") != nullptr || env.Find("transScale") != nullptr ||
                          env.Find("shininess") != nullptr;
    if (material.reflection) {
        ReadReflection(env, material);
    }
}

void ReadMatFx(const JsonValue& gtasa, MaterialState& material) {
    const JsonValue* dual = gtasa.Find("dualTexture");
    const JsonValue* bump = gtasa.Find("bumpMap");
    const auto name = [](const JsonValue* value, const char* key) {
        return value != nullptr ? model::TextureRefName(value->StringOr(key, "")) : std::string();
    };
    material.matFx = MatFxKey(
        dual != nullptr, name(dual, "texture"),
        dual != nullptr ? static_cast<uint32_t>(dual->NumberOr("sourceBlend", 0)) : 0,
        dual != nullptr ? static_cast<uint32_t>(dual->NumberOr("destinationBlend", 0)) : 0,
        bump != nullptr, bump != nullptr ? static_cast<float>(bump->NumberOr("coefficient", 0)) : 0,
        name(bump, "texture"), name(bump, "bumpedTexture"));
}

void ApplyGtasa(const JsonValue& gtasa, MaterialState& material) {
    uint8_t rgb[3];
    if (convert::ColourForPaintSlot(gtasa.StringOr("paint", ""), rgb) ||
        convert::ColourForLight(gtasa.StringOr("light", ""), rgb)) {
        material.colour = {rgb[0], rgb[1], rgb[2], material.colour[3]};
    }
    const JsonValue* legacy = gtasa.Find("legacyColor");
    if (legacy != nullptr && legacy->IsArray() && legacy->items.size() == 3) {
        for (size_t c = 0; c < 3; ++c) {
            material.legacyColour[c] = static_cast<int>(legacy->items[c].number);
        }
    }
    ReadMatFx(gtasa, material);
    if (const JsonValue* surface = gtasa.Find("surfaceProperties")) {
        material.ambient = static_cast<float>(surface->NumberOr("ambient", 1.0));
        material.diffuse = static_cast<float>(surface->NumberOr("diffuse", 1.0));
        material.specular = static_cast<float>(surface->NumberOr("specular", 1.0));
    }
    if (const JsonValue* env = gtasa.Find("envMap")) {
        ReadEnvMap(*env, material);
    } else if (const JsonValue* reflection = gtasa.Find("reflection")) {
        material.reflection = true;
        ReadReflection(*reflection, material);
    }
    if (const JsonValue* specular = gtasa.Find("specular")) {
        material.specularMaterial = true;
        material.specularLevel = static_cast<float>(specular->NumberOr("factor", 0.0));
        material.specularTexture = model::TextureRefName(specular->StringOr("texture", ""));
    }
}

MaterialState ReadMaterial(const cgltf_material* source) {
    MaterialState material;
    material.colour = {255, 255, 255, 255};
    if (source == nullptr) {
        return material;
    }
    const float* factor = source->pbr_metallic_roughness.base_color_factor;
    material.colour = {convert::ToSrgb8(factor[0]), convert::ToSrgb8(factor[1]),
                       convert::ToSrgb8(factor[2]), ToByte(factor[3])};
    const cgltf_texture* texture = source->pbr_metallic_roughness.base_color_texture.texture;
    if (texture != nullptr && texture->image != nullptr) {
        material.texture = model::ImageTextureName(texture->image);
    }
    JsonValue storage;
    if (const JsonValue* gtasa = ReadGtasaExtras(source->extras, storage)) {
        ApplyGtasa(*gtasa, material);
    }
    return material;
}

}

GeometryState ReadGeometry(const cgltf_mesh* mesh, const JsonValue* gtasa,
                           std::vector<std::string>& problems,
                           const std::vector<int>& boneOfJoint) {
    GeometryState geometry;
    geometry.lit = gtasa == nullptr || gtasa->BoolOr("lit", true);
    geometry.pipeline = gtasa != nullptr ? gtasa->StringOr("pipeline", "") : "";
    const bool normalsWanted = gtasa == nullptr || gtasa->BoolOr("normals", true);
    std::map<const cgltf_accessor*, size_t> bases;
    for (size_t p = 0; p < mesh->primitives_count; ++p) {
        const cgltf_primitive& primitive = mesh->primitives[p];
        const cgltf_attribute* position = FindAttribute(primitive, "POSITION");
        const bool strip = primitive.type == cgltf_primitive_type_triangle_strip;
        if (position == nullptr || primitive.indices == nullptr ||
            (primitive.type != cgltf_primitive_type_triangles && !strip)) {
            problems.push_back(std::string("mesh ") + (mesh->name ? mesh->name : "") +
                               ": primitive without POSITION, indices or triangles");
            continue;
        }
        geometry.normals = normalsWanted && FindAttribute(primitive, "NORMAL") != nullptr;
        geometry.prelit = FindAttribute(primitive, "COLOR_0") != nullptr;
        geometry.night = FindAttribute(primitive, "_NIGHT_COLOR") != nullptr;
        // The loader's geometry holds every set up to the highest one.
        geometry.texCoordSets = 0;
        for (int set = 0; set < static_cast<int>(VertexState{}.texCoords.size()); ++set) {
            const std::string name = "TEXCOORD_" + std::to_string(set);
            geometry.texCoordSets =
                FindAttribute(primitive, name.c_str()) != nullptr ? set + 1 : geometry.texCoordSets;
        }
        auto found = bases.find(position->data);
        if (found == bases.end()) {
            found = bases.emplace(position->data, geometry.vertices.size()).first;
            ReadVertices(primitive, found->second, boneOfJoint, geometry.vertices, problems);
        }
        const int material = static_cast<int>(geometry.materials.size());
        geometry.materials.push_back(ReadMaterial(primitive.material));
        model::MeshPart part;
        part.strip = strip;
        part.indices = gltf::ReadIndices(primitive.indices);
        for (const model::Triangle& triangle : model::PartTriangles(part)) {
            geometry.triangles.push_back(
                {static_cast<uint32_t>(found->second + triangle.vertices[0]),
                 static_cast<uint32_t>(found->second + triangle.vertices[1]),
                 static_cast<uint32_t>(found->second + triangle.vertices[2])});
            geometry.triangleMaterials.push_back(material);
        }
    }
    if (!geometry.normals) {
        for (VertexState& vertex : geometry.vertices) {
            vertex.normal = {};
        }
    }
    geometry.modulate = NeedsModulate(geometry.materials);
    return geometry;
}

convert::Matrix4 NodeLocalGta(const cgltf_node* node) {
    float values[16];
    gltf::LocalMatrix(node, values);
    convert::Matrix4 matrix;
    for (size_t i = 0; i < 16; ++i) {
        matrix.m[i] = values[i];
    }
    return convert::GltfToGta(matrix);
}

}
