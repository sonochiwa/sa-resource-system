#include "converter/convert/collision_builder.h"

#include "converter/convert/surface_names.h"
#include "converter/convert/transform.h"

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

// Spheres and boxes store CColSurface: material, piece, lighting, and a
// fourth byte the engine never reads.
void NoteUnreadByte(const formats::ColSurface& surface, const std::string& what,
                    std::vector<std::string>& notes) {
    if (surface.light != 0) {
        notes.push_back(what + ": unread surface byte " + std::to_string(surface.light) +
                        " dropped");
    }
}

// COL2 and later faces store material and lighting; COL1 faces store a full
// CColSurface whose third byte is the lighting.
uint8_t FaceLighting(const formats::ColSurface& surface, uint32_t version) {
    return version >= 2 ? surface.light : surface.brightness;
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
                std::vector<int>& nodes, std::vector<std::string>& notes, std::string& error) {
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
        WriteLighting(json, sphere.surface.brightness);
        json.UIntField("piece", sphere.surface.flag);
        json.EndObject();
        json.EndObject();
        json.EndObject();
        NoteUnreadByte(sphere.surface, "collision sphere " + std::to_string(i), notes);
        nodes.push_back(AddShapeNode(document, "collision sphere " + std::to_string(i),
                                     sphere.centre, json.Text()));
    }
    return true;
}

bool AddBoxes(gltf::Document& document, const formats::ColModel& collision,
              std::vector<int>& nodes, std::vector<std::string>& notes, std::string& error) {
    for (size_t i = 0; i < collision.boxes.size(); ++i) {
        const formats::ColBox& box = collision.boxes[i];
        const formats::Vec3 centre{(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f,
                                   (box.min.z + box.max.z) * 0.5f};
        const formats::Vec3 size{box.max.x - box.min.x, box.max.y - box.min.y,
                                 box.max.z - box.min.z};
        JsonWriter json(true);
        json.BeginObject();
        json.BeginObjectField("gtasa");
        json.BeginObjectField("collision");
        json.StringField("shape", "box");
        WriteVec3(json, "size", size);
        if (!WriteSurface(json, box.surface, error)) {
            return false;
        }
        WriteLighting(json, box.surface.brightness);
        json.UIntField("piece", box.surface.flag);
        json.EndObject();
        json.EndObject();
        json.EndObject();
        NoteUnreadByte(box.surface, "collision box " + std::to_string(i), notes);
        nodes.push_back(
            AddShapeNode(document, "collision box " + std::to_string(i), centre, json.Text()));
    }
    return true;
}

class CollisionMaterials {
public:
    CollisionMaterials(gltf::Document& target, uint32_t colVersion)
        : document(target), version(colVersion) {}

    int For(const formats::ColSurface& surface, std::string& error) {
        const uint8_t lighting = FaceLighting(surface, version);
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
    uint32_t version;
    std::map<std::pair<uint8_t, uint8_t>, int> materials;
};

bool AddFaceMesh(gltf::Document& document, CollisionMaterials& materials,
                 const std::vector<formats::Vec3>& vertices,
                 const std::vector<formats::ColFace>& faces, const std::string& name,
                 const std::string& extras, int& node, std::string& error) {
    std::vector<float> positions;
    for (const formats::Vec3& vertex : vertices) {
        const std::array<float, 3> converted = GtaToGltf(vertex.x, vertex.y, vertex.z);
        positions.insert(positions.end(), converted.begin(), converted.end());
    }
    const int position = document.AddFloatAccessor(positions, gltf::AccessorType::Vec3, true);
    std::map<int, std::vector<uint32_t>> byMaterial;
    for (const formats::ColFace& face : faces) {
        for (uint32_t vertex : face.vertices) {
            if (vertex >= vertices.size()) {
                error = name + ": face vertex " + std::to_string(vertex) + " out of range";
                return false;
            }
        }

        const int material = materials.For(face.surface, error);
        if (material < 0) {
            return false;
        }
        std::vector<uint32_t>& indices = byMaterial[material];
        indices.insert(indices.end(), face.vertices.begin(), face.vertices.end());
    }
    gltf::Mesh mesh;
    mesh.name = name;
    for (const auto& [material, indices] : byMaterial) {
        gltf::Primitive primitive;
        primitive.attributes.push_back({"POSITION", position});
        primitive.indices = document.AddIndexAccessor(indices, vertices.size());
        primitive.material = material;
        mesh.primitives.push_back(primitive);
    }
    document.meshes.push_back(mesh);
    gltf::Node meshNode;
    meshNode.name = name;
    meshNode.mesh = static_cast<int>(document.meshes.size() - 1);
    meshNode.extras = extras;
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
    if (!AddSpheres(document, collision, nodes, notes, error) ||
        !AddBoxes(document, collision, nodes, notes, error)) {
        return false;
    }
    CollisionMaterials materials(document, collision.version);
    int node = -1;
    if (!collision.faces.empty()) {
        if (!AddFaceMesh(document, materials, collision.vertices, collision.faces,
                         "collision mesh", R"({"gtasa":{"collision":{"shape":"mesh"}}})", node,
                         error)) {
            return false;
        }
        nodes.push_back(node);
    }
    if (!collision.shadowFaces.empty()) {
        if (!AddFaceMesh(document, materials, collision.shadowVertices, collision.shadowFaces,
                         "shadow mesh",
                         R"({"gtasa":{"collision":{"shape":"mesh","role":"shadow"}}})", node,
                         error)) {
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
