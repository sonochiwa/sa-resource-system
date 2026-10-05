#include "converter/convert/mesh_builder.h"

#include "converter/convert/colour_space.h"
#include "converter/convert/transform.h"
#include "converter/json_writer.h"

#include <algorithm>
#include <cstddef>

namespace convert {

namespace {

// Vertex colours as normalized u16: RGB linear (format.md 5.7), alpha b x 257.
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

// The used-bone list the loader derives without usedJoints (format.md 6.3):
// every bone with a non-zero weight, in ascending order.
std::vector<uint8_t> DerivedUsedBones(const formats::Skin& skin) {
    std::vector<bool> weighted(256, false);
    for (size_t v = 0; v < skin.indices.size(); ++v) {
        for (size_t i = 0; i < 4; ++i) {
            if (skin.weights[v][i] != 0.0f) {
                weighted[skin.indices[v][i]] = true;
            }
        }
    }
    std::vector<uint8_t> bones;
    for (size_t bone = 0; bone < weighted.size(); ++bone) {
        if (weighted[bone]) {
            bones.push_back(static_cast<uint8_t>(bone));
        }
    }
    return bones;
}

std::string MeshExtras(const SourceGeometry& geometry, const SourceAtomic& atomic,
                       const std::vector<int>& slots, std::vector<std::string>& notes,
                       const std::string& name) {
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
    if (!std::is_sorted(slots.begin(), slots.end())) {
        json.BeginArrayField("materialSlots");
        for (const int slot : slots) {
            json.Int(slot);
        }
        json.EndArray();
    }
    // The skin's joints are the HAnim nodes in order, so a bone index is a
    // joint index.
    if (geometry.hasSkin && geometry.skin.usedBones != DerivedUsedBones(geometry.skin)) {
        json.BeginArrayField("usedJoints");
        for (const uint8_t bone : geometry.skin.usedBones) {
            json.Int(bone);
        }
        json.EndArray();
    }
    json.EndObject();
    json.EndObject();
    // Everything at its default: no extras at all.
    return json.Text() == R"({"gtasa":{}})" ? std::string() : json.Text();
}

// One primitive per engine mesh, in the order the engine draws them, with
// the indices as the Bin Mesh PLG holds them: strips stay strips. A geometry
// without meshes (none in the game) gets one list per material.
struct PlannedPrimitive {
    size_t material = 0;
    bool strip = false;
    std::vector<uint32_t> indices;
};

std::vector<PlannedPrimitive> PlanPrimitives(const SourceGeometry& geometry) {
    std::vector<PlannedPrimitive> primitives;
    for (const SourceMesh& mesh : geometry.meshes) {
        primitives.push_back(
            {mesh.material, geometry.stripMeshes, {mesh.indices.begin(), mesh.indices.end()}});
    }
    if (!geometry.meshes.empty()) {
        return primitives;
    }
    for (size_t slot = 0; slot < geometry.materials.size(); ++slot) {
        PlannedPrimitive primitive{slot, false, {}};
        for (const SourceTriangle& triangle : geometry.triangles) {
            if (triangle.material == slot) {
                primitive.indices.insert(primitive.indices.end(), triangle.vertices.begin(),
                                         triangle.vertices.end());
            }
        }
        primitives.push_back(std::move(primitive));
    }
    return primitives;
}

// Each kept primitive's material list position: the rank of its slot among
// the slots kept, so materials without triangles leave no gap.
std::vector<int> MaterialSlots(const std::vector<PlannedPrimitive>& primitives) {
    std::vector<int> slots;
    for (size_t p = 0; p < primitives.size(); ++p) {
        int rank = 0;
        for (size_t other = 0; other < primitives.size(); ++other) {
            const size_t a = primitives[other].material;
            const size_t b = primitives[p].material;
            rank += a < b || (a == b && other < p) ? 1 : 0;
        }
        slots.push_back(rank);
    }
    return slots;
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
    for (const SourceMesh& part : source.meshes) {
        for (uint16_t vertex : part.indices) {
            if (vertex >= source.positions.size()) {
                error = "mesh " + name + " has an index " + std::to_string(vertex) + " of " +
                        std::to_string(source.positions.size()) + " vertices";
                return false;
            }
        }
    }
    const SourceGeometry& geometry = source;
    gltf::Mesh result;
    result.name = name;
    const std::vector<gltf::Attribute> attributes = BuildAttributes(document, geometry);
    std::vector<PlannedPrimitive> planned = PlanPrimitives(geometry);
    for (size_t i = 0; i < planned.size();) {
        if (planned[i].indices.size() >= 3) {
            ++i;
            continue;
        }
        notes.push_back("mesh " + name + ": material " + std::to_string(planned[i].material) +
                        " has no triangles; dropped");
        planned.erase(planned.begin() + static_cast<ptrdiff_t>(i));
    }
    for (const PlannedPrimitive& part : planned) {
        gltf::Primitive primitive;
        primitive.attributes = attributes;
        primitive.strip = part.strip;
        primitive.indices = document.AddIndexAccessor(part.indices, geometry.positions.size());
        const std::string where = "mesh " + name + " material " + std::to_string(part.material);
        if (!materials.MaterialFor(geometry.materials[part.material], where, primitive.material,
                                   error)) {
            return false;
        }
        result.primitives.push_back(primitive);
    }
    if (result.primitives.empty()) {
        error = "mesh " + name + " has no triangles";
        return false;
    }
    result.extras = MeshExtras(geometry, atomic, MaterialSlots(planned), notes, name);
    document.meshes.push_back(result);
    mesh = static_cast<int>(document.meshes.size() - 1);
    return true;
}

}
