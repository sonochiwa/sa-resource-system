#include "converter/convert/collision_builder.h"

#include "converter/convert/surface_names.h"
#include "converter/convert/transform.h"

#include <cmath>
#include <cstdlib>
#include <limits>
#include <map>
#include <utility>

namespace convert {

namespace {

// Collision materials are only previewed in viewers: a neutral grey.
constexpr float kPreviewGrey = 0.5f;

void WriteVec3(JsonWriter& json, const char* key, const formats::Vec3& vector) {
    json.BeginArrayField(key);
    json.Float(vector.x);
    json.Float(vector.y);
    json.Float(vector.z);
    json.EndArray();
}

// The light byte holds day brightness in the low nibble, night in the high one.
void WriteLighting(JsonWriter& json, uint8_t light) {
    json.BeginObjectField("lighting");
    json.UIntField("day", light & 0xF);
    json.UIntField("night", light >> 4);
    json.EndObject();
}

bool WriteSurface(JsonWriter& json, const formats::ColSurface& surface, std::string& error) {
    const char* name = SurfaceName(surface.material);
    if (name == nullptr) {
        error = "collision surface " + std::to_string(surface.material) + " has no name";
        return false;
    }
    json.StringField("surface", name);
    return true;
}

// COL2 and later spheres and boxes store CColSurface: material, piece,
// lighting, and a fourth byte no engine code is known to read, kept as `light`
// (default 0). COL1 stores material, piece, an unused byte and the lighting;
// the engine copies material, piece and lighting only, so `light` stays unset.
void WriteShapeSurface(JsonWriter& json, const formats::ColSurface& surface, uint32_t version) {
    WriteLighting(json, version >= 2 ? surface.brightness : surface.light);
    json.UIntField("piece", surface.flag);
    if (version >= 2 && surface.light != 0) {
        json.UIntField("light", surface.light);
    }
}

int AddShapeNode(gltf::Document& document, const std::string& name, const formats::Vec3& centre,
                 std::string extras) {
    gltf::Node node;
    node.name = name;
    node.translation = GtaToGltf(centre.x, centre.y, centre.z);
    node.extras = std::move(extras);
    return document.AddNode(std::move(node));
}

bool AddSpheres(gltf::Document& document, const formats::ColModel& collision,
                std::vector<int>& nodes, std::string& error) {
    for (size_t i = 0; i < collision.spheres.size(); ++i) {
        const formats::ColSphere& sphere = collision.spheres[i];
        JsonWriter json(true);
        json.BeginObject();
        json.BeginObjectField("gtasa");
        json.BeginObjectField("collision");
        json.StringField("shape", "sphere");
        json.FloatField("radius", sphere.radius);
        if (!WriteSurface(json, sphere.surface, error)) {
            return false;
        }
        WriteShapeSurface(json, sphere.surface, collision.version);
        json.EndObject();
        json.EndObject();
        json.EndObject();
        nodes.push_back(AddShapeNode(document, "collision sphere " + std::to_string(i),
                                     sphere.centre, json.Text()));
    }
    return true;
}

// The centre and half extent along one axis from which the loader's float
// arithmetic (collision::PlaceBox: centre minus and plus half the size)
// gives back the stored min and max exactly; the nearest pair to the
// midpoint and half difference, which themselves miss by a float step at
// times.
float Steps(float value, int steps) {
    const float toward = steps < 0 ? -std::numeric_limits<float>::infinity()
                                   : std::numeric_limits<float>::infinity();
    for (int i = 0; i < std::abs(steps); ++i) {
        value = std::nextafter(value, toward);
    }
    return value;
}

void BoxAxis(float min, float max, float& centre, float& half) {
    const float midpoint = static_cast<float>((static_cast<double>(min) + max) * 0.5);
    const float extent = static_cast<float>((static_cast<double>(max) - min) * 0.5);
    centre = midpoint;
    half = extent;
    // Pairs by their distance in float steps from the starting pair.
    constexpr int kSteps = 4;
    for (int distance = 0; distance <= 2 * kSteps; ++distance) {
        for (int ci = -kSteps; ci <= kSteps; ++ci) {
            const int hi = distance - std::abs(ci);
            if (hi < 0 || hi > kSteps) {
                continue;
            }
            for (const int h : {hi, -hi}) {
                const float c = Steps(midpoint, ci);
                const float e = Steps(extent, h);
                const volatile float low = c - e;
                const volatile float high = c + e;
                if (low == min && high == max) {
                    centre = c;
                    half = e;
                    return;
                }
            }
        }
    }
}

bool AddBoxes(gltf::Document& document, const formats::ColModel& collision,
              std::vector<int>& nodes, std::string& error) {
    for (size_t i = 0; i < collision.boxes.size(); ++i) {
        const formats::ColBox& box = collision.boxes[i];
        formats::Vec3 centre;
        formats::Vec3 half;
        BoxAxis(box.min.x, box.max.x, centre.x, half.x);
        BoxAxis(box.min.y, box.max.y, centre.y, half.y);
        BoxAxis(box.min.z, box.max.z, centre.z, half.z);
        const formats::Vec3 size{half.x * 2.0f, half.y * 2.0f, half.z * 2.0f};
        JsonWriter json(true);
        json.BeginObject();
        json.BeginObjectField("gtasa");
        json.BeginObjectField("collision");
        json.StringField("shape", "box");
        WriteVec3(json, "size", size);
        if (!WriteSurface(json, box.surface, error)) {
            return false;
        }
        WriteShapeSurface(json, box.surface, collision.version);
        json.EndObject();
        json.EndObject();
        json.EndObject();
        nodes.push_back(
            AddShapeNode(document, "collision box " + std::to_string(i), centre, json.Text()));
    }
    return true;
}

class CollisionMaterials {
public:
    explicit CollisionMaterials(gltf::Document& target) : document(target) {}

    // Faces of every version keep the lighting in the last surface byte: COL2
    // stores material and lighting, COL1 a full surface the engine copies
    // material and lighting from.
    int For(const formats::ColSurface& surface, std::string& error) {
        const uint8_t lighting = surface.light;
        const std::pair<uint8_t, uint8_t> key{surface.material, lighting};
        const auto found = materials.find(key);
        if (found != materials.end()) {
            return found->second;
        }
        JsonWriter json(true);
        json.BeginObject();
        json.BeginObjectField("gtasa");
        if (!WriteSurface(json, surface, error)) {
            return -1;
        }
        WriteLighting(json, lighting);
        json.EndObject();
        json.EndObject();
        gltf::Material material;
        material.name = std::string("collision ") + SurfaceName(surface.material) + " " +
                        std::to_string(lighting & 0xF) + "/" + std::to_string(lighting >> 4);
        material.baseColor = {kPreviewGrey, kPreviewGrey, kPreviewGrey, 1.0f};
        material.extras = json.Text();
        document.materials.push_back(material);
        const int index = static_cast<int>(document.materials.size() - 1);
        materials.emplace(key, index);
        return index;
    }

private:
    gltf::Document& document;
    std::map<std::pair<uint8_t, uint8_t>, int> materials;
};

// The position the game keeps for a vertex: COL2 and later store 1/128 m
// steps already; the COL1 loader (CFileLoader::LoadCollisionModel 0x537580)
// multiplies by 128 and cuts toward zero (_ftol 0x821B40) into an int16.
formats::Vec3 KeptVertex(const formats::Vec3& vertex, uint32_t version) {
    if (version >= 2) {
        return vertex;
    }
    const auto keep = [](float value) {
        const auto steps = static_cast<int16_t>(static_cast<int32_t>(value * 128.0f));
        return steps / 128.0f;
    };
    return {keep(vertex.x), keep(vertex.y), keep(vertex.z)};
}

struct MeshSpec {
    const char* name;
    // Extras before the faceOrder key, without the closing braces.
    const char* extras;
};

// One primitive per collision material, numbered in the order the faces
// first use them, and, when the faces of a material do not follow each
// other, the faceOrder runs that put them back in the game's order.
bool AddFaceMesh(gltf::Document& document, CollisionMaterials& materials,
                 const std::vector<formats::Vec3>& vertices,
                 const std::vector<formats::ColFace>& faces, uint32_t version,
                 const MeshSpec& spec, int& node, std::string& error) {
    std::vector<float> positions;
    for (const formats::Vec3& vertex : vertices) {
        const formats::Vec3 kept = KeptVertex(vertex, version);
        const std::array<float, 3> converted = GtaToGltf(kept.x, kept.y, kept.z);
        positions.insert(positions.end(), converted.begin(), converted.end());
    }
    const int position = document.AddFloatAccessor(positions, gltf::AccessorType::Vec3, true);
    std::map<int, size_t> primitiveOf;
    std::vector<int> primitiveMaterials;
    std::vector<std::vector<uint32_t>> indices;
    std::vector<std::pair<size_t, size_t>> runs;
    for (const formats::ColFace& face : faces) {
        for (uint32_t vertex : face.vertices) {
            if (vertex >= vertices.size()) {
                error = std::string(spec.name) + ": face vertex " + std::to_string(vertex) +
                        " out of range";
                return false;
            }
        }
        const int material = materials.For(face.surface, error);
        if (material < 0) {
            return false;
        }
        const auto [found, added] = primitiveOf.emplace(material, primitiveMaterials.size());
        if (added) {
            primitiveMaterials.push_back(material);
            indices.emplace_back();
        }
        const size_t primitive = found->second;
        indices[primitive].insert(indices[primitive].end(), face.vertices.begin(),
                                  face.vertices.end());
        if (runs.empty() || runs.back().first != primitive) {
            runs.push_back({primitive, 0});
        }
        ++runs.back().second;
    }
    gltf::Mesh mesh;
    mesh.name = spec.name;
    for (size_t p = 0; p < primitiveMaterials.size(); ++p) {
        gltf::Primitive primitive;
        primitive.attributes.push_back({"POSITION", position});
        primitive.indices = document.AddIndexAccessor(indices[p], vertices.size());
        primitive.material = primitiveMaterials[p];
        mesh.primitives.push_back(primitive);
    }
    document.meshes.push_back(mesh);
    std::string extras = spec.extras;
    if (runs.size() > primitiveMaterials.size()) {
        extras += ",\"faceOrder\":[";
        for (size_t i = 0; i < runs.size(); ++i) {
            extras += (i ? ",[" : "[") + std::to_string(runs[i].first) + "," +
                      std::to_string(runs[i].second) + "]";
        }
        extras += "]";
    }
    gltf::Node meshNode;
    meshNode.name = spec.name;
    meshNode.mesh = static_cast<int>(document.meshes.size() - 1);
    meshNode.extras = extras + "}}}";
    node = document.AddNode(std::move(meshNode));
    return true;
}

}

void WriteCollisionBounds(JsonWriter& json, const formats::ColModel& collision) {
    json.BeginObjectField("collisionBounds");
    WriteVec3(json, "min", collision.boundsMin);
    WriteVec3(json, "max", collision.boundsMax);
    WriteVec3(json, "center", collision.sphereCentre);
    json.FloatField("radius", collision.sphereRadius);
    json.EndObject();
}

bool BuildCollision(gltf::Document& document, const formats::ColModel& collision, int rootNode,
                    std::vector<std::string>& notes, std::string& error) {
    std::vector<int> nodes;
    if (!AddSpheres(document, collision, nodes, error) ||
        !AddBoxes(document, collision, nodes, error)) {
        return false;
    }
    CollisionMaterials materials(document);
    int node = -1;
    if (!collision.faces.empty()) {
        if (!AddFaceMesh(document, materials, collision.vertices, collision.faces,
                         collision.version,
                         {"collision mesh", R"({"gtasa":{"collision":{"shape":"mesh")"}, node,
                         error)) {
            return false;
        }
        nodes.push_back(node);
    }
    if (!collision.shadowFaces.empty()) {
        if (!AddFaceMesh(document, materials, collision.shadowVertices, collision.shadowFaces,
                         collision.version,
                         {"shadow mesh",
                          R"({"gtasa":{"collision":{"shape":"mesh","role":"shadow")"},
                         node, error)) {
            return false;
        }
        nodes.push_back(node);
    }
    if (!collision.lines.empty()) {
        notes.push_back(std::to_string(collision.lines.size()) +
                        " collision lines dropped; the format has no lines");
    }
    std::vector<int>& children = document.nodes[static_cast<size_t>(rootNode)].children;
    children.insert(children.end(), nodes.begin(), nodes.end());
    return true;
}

}
