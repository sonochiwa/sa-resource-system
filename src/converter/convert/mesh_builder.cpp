#include "converter/convert/mesh_builder.h"

#include "converter/convert/colour_space.h"
#include "converter/convert/transform.h"
#include "converter/json_writer.h"

#include <algorithm>
#include <set>

namespace convert {

namespace {

// Vertex colours as normalized u16: RGB linear (format.md 3.7), alpha b x 257.
std::vector<uint16_t> ColourShorts(const std::vector<formats::Rgba>& colours) {
    constexpr uint16_t kAlphaScale = 257;
    std::vector<uint16_t> values;
    values.reserve(colours.size() * 4);
    for (const formats::Rgba& colour : colours) {
        values.insert(values.end(), {ToLinearU16(colour.r), ToLinearU16(colour.g),
                                     ToLinearU16(colour.b),
                                     static_cast<uint16_t>(colour.a * kAlphaScale)});
    }
    return values;
}

std::vector<float> Vectors(const std::vector<formats::Vec3>& vectors) {
    std::vector<float> values;
    values.reserve(vectors.size() * 3);
    for (const formats::Vec3& vector : vectors) {
        const std::array<float, 3> converted = GtaToGltf(vector.x, vector.y, vector.z);
        values.insert(values.end(), converted.begin(), converted.end());
    }
    return values;
}

// JOINTS_0 holds the RW bone indices, which index the skin's joints in HAnim
// order; WEIGHTS_0 the weights as stored.
void AddSkinAttributes(gltf::Document& document, const formats::Skin& skin,
                       std::vector<gltf::Attribute>& attributes) {
    std::vector<uint8_t> joints;
    std::vector<float> weights;
    joints.reserve(skin.indices.size() * 4);
    weights.reserve(skin.weights.size() * 4);
    for (size_t i = 0; i < skin.indices.size(); ++i) {
        joints.insert(joints.end(), skin.indices[i].begin(), skin.indices[i].end());
        weights.insert(weights.end(), skin.weights[i].begin(), skin.weights[i].end());
    }
    attributes.push_back(
        {"JOINTS_0", document.AddByteAccessor(joints, gltf::AccessorType::Vec4, false)});
    attributes.push_back(
        {"WEIGHTS_0", document.AddFloatAccessor(weights, gltf::AccessorType::Vec4, false)});
}

std::vector<gltf::Attribute> BuildAttributes(gltf::Document& document,
                                             const SourceGeometry& geometry) {
    std::vector<gltf::Attribute> attributes;
    const size_t count = geometry.positions.size();
    attributes.push_back(
        {"POSITION", document.AddFloatAccessor(Vectors(geometry.positions),
                                               gltf::AccessorType::Vec3, true)});
    if ((geometry.format & kGeometryNormals) != 0 && geometry.normals.size() == count) {
        attributes.push_back(
            {"NORMAL", document.AddFloatAccessor(Vectors(geometry.normals),
                                                 gltf::AccessorType::Vec3, false)});
    }
    for (size_t set = 0; set < geometry.texCoords.size(); ++set) {
        if (geometry.texCoords[set].size() != count) {
            continue;
        }
        std::vector<float> values;
        for (const formats::Vec2& uv : geometry.texCoords[set]) {
            values.push_back(uv.x);
            values.push_back(uv.y);
        }
        attributes.push_back({"TEXCOORD_" + std::to_string(set),
                              document.AddFloatAccessor(values, gltf::AccessorType::Vec2, false)});
    }
    if ((geometry.format & kGeometryPrelit) != 0 && geometry.prelight.size() == count) {
        const int colours = document.AddShortAccessor(ColourShorts(geometry.prelight),
                                                      gltf::AccessorType::Vec4, true);
        attributes.push_back({"COLOR_0", colours});
    }
    if (geometry.night.present && geometry.night.colours.size() == count) {
        attributes.push_back(
            {"_NIGHT_COLOR", document.AddShortAccessor(ColourShorts(geometry.night.colours),
                                                       gltf::AccessorType::Vec4, true)});
    }
    if (geometry.hasSkin && geometry.skin.indices.size() == count) {
        AddSkinAttributes(document, geometry.skin, attributes);
    }
    return attributes;
}

std::string MeshExtras(const SourceGeometry& geometry, const SourceAtomic& atomic,
                       std::vector<std::string>& notes, const std::string& name) {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    if ((geometry.format & kGeometryNormals) == 0) {
        json.BoolField("normals", false);
    }
    if ((geometry.format & kGeometryLight) == 0) {
        json.BoolField("lit", false);
    }
    if (atomic.hasPipeline) {
        const char* pipeline = PipelineName(atomic.pipeline);
        if (pipeline != nullptr) {
            json.StringField("pipeline", pipeline);
        } else {
            notes.push_back("mesh " + name + ": pipeline " + std::to_string(atomic.pipeline) +
                            " has no mesh.pipeline value; dropped");
        }
    }
    json.EndObject();
    json.EndObject();
    // Everything at its default: no extras at all.
    return json.Text() == R"({"gtasa":{}})" ? std::string() : json.Text();
}

template <typename T>
void CopyElement(std::vector<T>& values, size_t index) {
    if (index < values.size()) {
        values.push_back(values[index]);
    }
}

// Blender keeps one face per set of vertices, so the second triangle of a
// double-sided pair that shares its vertices would be lost on import. Such
// triangles get their own copies of the vertices; the copies are identical,
// so a welding loader still builds the vanilla geometry.
SourceGeometry SplitRepeatedTriangles(const SourceGeometry& source, size_t& copies) {
    SourceGeometry geometry = source;
    std::set<std::array<uint16_t, 3>> seen;
    for (SourceTriangle& triangle : geometry.triangles) {
        std::array<uint16_t, 3> corners = triangle.vertices;
        std::sort(corners.begin(), corners.end());
        if (seen.insert(corners).second) {
            continue;
        }
        for (uint16_t& vertex : triangle.vertices) {
            const size_t index = vertex;
            vertex = static_cast<uint16_t>(geometry.positions.size());
            CopyElement(geometry.positions, index);
            CopyElement(geometry.normals, index);
            CopyElement(geometry.prelight, index);
            for (std::vector<formats::Vec2>& uvs : geometry.texCoords) {
                CopyElement(uvs, index);
            }
            CopyElement(geometry.night.colours, index);
            CopyElement(geometry.skin.indices, index);
            CopyElement(geometry.skin.weights, index);
            ++copies;
        }
    }
    return geometry;
}

}

const char* PipelineName(uint32_t pipelineId) {
    switch (pipelineId) {
    case kPipelineBuildingDayNight:
        return "buildingDayNight";
    case kPipelineVehicle:
        return "vehicle";
    case kPipelineBuilding:
        return "building";
    default:
        return nullptr;
    }
}

bool BuildGeometryMesh(gltf::Document& document, MaterialBuilder& materials,
                       const SourceGeometry& source, const SourceAtomic& atomic,
                       const std::string& name, std::vector<std::string>& notes, int& mesh,
                       std::string& error) {
    if (source.morphTargets != 1) {
        error = "mesh " + name + " has " + std::to_string(source.morphTargets) +
                " morph targets; the format keeps one";
        return false;
    }
    for (const SourceTriangle& triangle : source.triangles) {
        for (uint16_t vertex : triangle.vertices) {
            if (vertex >= source.positions.size()) {
                error = "mesh " + name + " has a triangle with vertex " + std::to_string(vertex) +
                        " of " + std::to_string(source.positions.size());
                return false;
            }
        }
    }
    size_t copies = 0;
    const SourceGeometry geometry = SplitRepeatedTriangles(source, copies);
    if (copies > 0) {
        notes.push_back("mesh " + name + ": " + std::to_string(copies / 3) +
                        " triangles repeat the vertices of another; their vertices are copied");
    }
    if (geometry.positions.size() > 0xFFFF) {
        error = "mesh " + name + " has more than 65535 vertices after copying";
        return false;
    }
    gltf::Mesh result;
    result.name = name;
    const std::vector<gltf::Attribute> attributes = BuildAttributes(document, geometry);
    for (size_t slot = 0; slot < geometry.materials.size(); ++slot) {
        std::vector<uint32_t> indices;
        for (const SourceTriangle& triangle : geometry.triangles) {
            if (triangle.material == slot) {
                indices.insert(indices.end(), triangle.vertices.begin(), triangle.vertices.end());
            }
        }
        if (indices.empty()) {
            notes.push_back("mesh " + name + ": material " + std::to_string(slot) +
                            " has no triangles; dropped");
            continue;
        }
        gltf::Primitive primitive;
        primitive.attributes = attributes;
        primitive.indices = document.AddIndexAccessor(indices, geometry.positions.size());
        const std::string where = "mesh " + name + " material " + std::to_string(slot);
        if (!materials.MaterialFor(geometry.materials[slot], where, primitive.material, error)) {
            return false;
        }
        result.primitives.push_back(primitive);
    }
    if (result.primitives.empty()) {
        error = "mesh " + name + " has no triangles";
        return false;
    }
    result.extras = MeshExtras(geometry, atomic, notes, name);
    document.meshes.push_back(result);
    mesh = static_cast<int>(document.meshes.size() - 1);
    return true;
}

}
