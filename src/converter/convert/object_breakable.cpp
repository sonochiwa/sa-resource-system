#include "converter/convert/object_breakable.h"

#include "converter/convert/colour_space.h"
#include "converter/convert/transform.h"
#include "converter/json_writer.h"

#include <cmath>

namespace convert {

namespace {

constexpr uint16_t kAlphaScale = 257;

// A material colour float as the byte it was written from.
bool ColourByte(float value, uint8_t& byte) {
    const float scaled = value * 255.0f;
    const float rounded = std::round(scaled);
    if (rounded < 0.0f || rounded > 255.0f) {
        return false;
    }
    byte = static_cast<uint8_t>(rounded);
    return static_cast<float>(byte) / 255.0f == value;
}

std::vector<float> Positions(const std::vector<formats::Vec3>& positions) {
    std::vector<float> values;
    values.reserve(positions.size() * 3);
    for (const formats::Vec3& position : positions) {
        const std::array<float, 3> converted = GtaToGltf(position.x, position.y, position.z);
        values.insert(values.end(), converted.begin(), converted.end());
    }
    return values;
}

std::vector<uint16_t> Colours(const std::vector<formats::Rgba>& colours) {
    std::vector<uint16_t> values;
    values.reserve(colours.size() * 4);
    for (const formats::Rgba& colour : colours) {
        values.insert(values.end(), {ToLinearU16(colour.r), ToLinearU16(colour.g),
                                     ToLinearU16(colour.b),
                                     static_cast<uint16_t>(colour.a * kAlphaScale)});
    }
    return values;
}

bool FragmentMaterial(MaterialBuilder& materials, const TextureBinder& textures,
                      const formats::BreakableMaterial& source, const std::string& where,
                      std::vector<std::string>& notes, int& index, std::string& error) {
    SourceMaterial material;
    const float channels[3] = {source.colour.x, source.colour.y, source.colour.z};
    uint8_t* bytes[3] = {&material.colour.r, &material.colour.g, &material.colour.b};
    for (int c = 0; c < 3; ++c) {
        if (!ColourByte(channels[c], *bytes[c])) {
            material.hasBreakableColour = true;
        }
    }
    material.breakableColour = {channels[0], channels[1], channels[2]};
    material.colour.a = 255;
    if (!source.texture.empty()) {
        material.textured = true;
        material.texture = source.texture;
        const TextureImage* image = textures.Resolve(source.texture);
        material.filterAddressing = image != nullptr ? image->filterAddressing : 0;
    }
    // BreakableStreamRead (0x59CEC0) passes the mask name only to
    // RwTextureRead, which finds the texture by name in the model's
    // dictionary; a mask is read only for a texture loaded from image files.
    if (!source.mask.empty()) {
        notes.push_back(where + ": mask name " + source.mask +
                        " dropped; the game finds the texture by name without it");
    }
    return materials.MaterialFor(material, where, index, error);
}

}

bool BuildBreakable(gltf::Document& document, MaterialBuilder& materials,
                    const TextureBinder& textures, const formats::Breakable& breakable,
                    int parentNode, const std::string& where, std::vector<std::string>& notes,
                    std::string& error) {
    std::vector<gltf::Attribute> attributes;
    attributes.push_back({"POSITION", document.AddFloatAccessor(Positions(breakable.positions),
                                                                gltf::AccessorType::Vec3, true)});
    std::vector<float> uv;
    for (const formats::Vec2& coordinate : breakable.texCoords) {
        uv.push_back(coordinate.x);
        uv.push_back(coordinate.y);
    }
    attributes.push_back(
        {"TEXCOORD_0", document.AddFloatAccessor(uv, gltf::AccessorType::Vec2, false)});
    attributes.push_back({"COLOR_0", document.AddShortAccessor(Colours(breakable.colours),
                                                               gltf::AccessorType::Vec4, true)});
    gltf::Mesh mesh;
    mesh.name = "breakable";
    for (size_t m = 0; m < breakable.materials.size(); ++m) {
        std::vector<uint32_t> indices;
        for (const formats::BreakableTriangle& triangle : breakable.triangles) {
            if (triangle.material == m) {
                indices.insert(indices.end(), triangle.vertices.begin(), triangle.vertices.end());
            }
        }
        const std::string label = where + " breakable material " + std::to_string(m);
        if (indices.empty()) {
            notes.push_back(label + ": no triangles; dropped");
            continue;
        }
        gltf::Primitive primitive;
        primitive.attributes = attributes;
        primitive.indices = document.AddIndexAccessor(indices, breakable.positions.size());
        if (!FragmentMaterial(materials, textures, breakable.materials[m], label, notes,
                              primitive.material, error)) {
            return false;
        }
        mesh.primitives.push_back(primitive);
    }
    if (mesh.primitives.empty()) {
        notes.push_back(where + ": breakable data without triangles dropped");
        return true;
    }
    document.meshes.push_back(mesh);
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    json.StringField("role", "breakable");
    json.BeginObjectField("breakable");
    json.UIntField("positionRule", breakable.positionRule);
    json.EndObject();
    json.EndObject();
    json.EndObject();
    if (breakable.positionRule > 1) {
        notes.push_back(where + ": breakable position rule " +
                        std::to_string(breakable.positionRule) + " is outside 0-1");
    }
    gltf::Node node;
    node.name = "breakable";
    node.mesh = static_cast<int>(document.meshes.size() - 1);
    node.extras = json.Text();
    const int index = document.AddNode(std::move(node));
    document.nodes[static_cast<size_t>(parentNode)].children.push_back(index);
    return true;
}

}
