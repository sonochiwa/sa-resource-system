#include "vehicle/vehicle_collision.h"

#include "core/json.h"
#include "game/addresses.h"
#include "vehicle/surface_names.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>

namespace vehicle {
namespace {

// Vertices are int16 in 1/128 m.
constexpr float kVertexScale = 128.0f;
constexpr float kVertexLimit = 255.99f;
// Vehicle collision lighting defaults, day and night (format.md 8).
constexpr int kDefaultDay = 15;
constexpr int kDefaultNight = 15;
// COL3 flags: the model has collision data, and a shadow mesh.
constexpr uint32_t kFlagNotEmpty = 0x2;
constexpr uint32_t kFlagShadowMesh = 0x10;
// Offsets in the file count from the byte after the four-character code.
constexpr size_t kOffsetBase = 4;
// The size field counts from the byte after itself.
constexpr size_t kSizeFieldEnd = 8;
constexpr size_t kModelNameLength = 22;

using Vertex = std::array<int16_t, 3>;

struct Shape {
    model::Vec3 a;
    model::Vec3 b;
    float radius;
    uint8_t surface[4];
};

struct Face {
    uint16_t corners[3];
    uint8_t material;
    uint8_t light;
};

struct FaceSet {
    std::vector<Vertex> vertices;
    std::map<Vertex, uint16_t> welded;
    std::vector<Face> faces;
};

struct Collision {
    std::vector<Shape> spheres;
    std::vector<Shape> boxes;
    FaceSet faces;
    FaceSet shadow;
};

bool ParseGtasa(const char* json, core::JsonValue& storage, const core::JsonValue*& gtasa) {
    std::string error;
    gtasa = nullptr;
    if (json && core::ParseJson(json, std::strlen(json), storage, error)) {
        gtasa = storage.Find("gtasa");
    }
    return gtasa != nullptr;
}

model::Vec3 ReadVec3(const core::JsonValue* value) {
    model::Vec3 v = {0.0f, 0.0f, 0.0f};
    if (value && value->IsArray() && value->Items().size() == 3) {
        v = {static_cast<float>(value->Items()[0].AsNumber(0.0)),
             static_cast<float>(value->Items()[1].AsNumber(0.0)),
             static_cast<float>(value->Items()[2].AsNumber(0.0))};
    }
    return v;
}

uint8_t Lighting(const core::JsonValue& owner) {
    const core::JsonValue* lighting = owner.Find("lighting");
    const int day =
        static_cast<int>(lighting ? lighting->NumberOr("day", kDefaultDay) : kDefaultDay);
    const int night =
        static_cast<int>(lighting ? lighting->NumberOr("night", kDefaultNight) : kDefaultNight);
    return static_cast<uint8_t>((day & 0xF) | (night & 0xF) << 4);
}

bool Surface(const core::JsonValue& owner, uint8_t& surface, std::string& error) {
    const std::string name = owner.StringOr("surface", "DEFAULT");
    const int index = SurfaceIndex(name);
    if (index < 0) {
        error = "unknown collision surface " + name;
        return false;
    }
    surface = static_cast<uint8_t>(index);
    return true;
}

bool AddShape(const core::JsonValue& collision, const model::Mat4& world, Collision& out,
              std::string& error) {
    Shape shape = {};
    const model::Vec3 centre = {world.m[12], world.m[13], world.m[14]};
    if (!Surface(collision, shape.surface[0], error)) {
        return false;
    }
    shape.surface[1] = static_cast<uint8_t>(collision.NumberOr("piece", 0.0));
    shape.surface[2] = Lighting(collision);
    shape.surface[3] = static_cast<uint8_t>(collision.NumberOr("light", 0.0));
    const std::string kind = collision.StringOr("shape", "");
    if (kind == "sphere") {
        shape.a = centre;
        shape.radius = static_cast<float>(collision.NumberOr("radius", 0.0));
        out.spheres.push_back(shape);
    } else if (kind == "box") {
        const model::Vec3 half = ReadVec3(collision.Find("size"));
        shape.a = {centre.x - half.x * 0.5f, centre.y - half.y * 0.5f, centre.z - half.z * 0.5f};
        shape.b = {centre.x + half.x * 0.5f, centre.y + half.y * 0.5f, centre.z + half.z * 0.5f};
        out.boxes.push_back(shape);
    } else {
        error = "unknown collision shape " + kind;
        return false;
    }
    return true;
}

bool Compress(const model::Vec3& v, Vertex& out) {
    const float values[3] = {v.x, v.y, v.z};
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(values[i]) > kVertexLimit) {
            return false;
        }
        out[static_cast<size_t>(i)] = static_cast<int16_t>(std::lround(values[i] * kVertexScale));
    }
    return true;
}

uint16_t Weld(FaceSet& set, const Vertex& vertex) {
    const auto found = set.welded.find(vertex);
    if (found != set.welded.end()) {
        return found->second;
    }
    const uint16_t index = static_cast<uint16_t>(set.vertices.size());
    set.vertices.push_back(vertex);
    set.welded.emplace(vertex, index);
    return index;
}

bool AddPrimitive(const cgltf_primitive& primitive, const model::Mat4& world, FaceSet& set,
                  std::string& error) {
    const cgltf_accessor* positions = nullptr;
    for (cgltf_size a = 0; a < primitive.attributes_count; ++a) {
        if (primitive.attributes[a].type == cgltf_attribute_type_position) {
            positions = primitive.attributes[a].data;
        }
    }
    core::JsonValue storage;
    const core::JsonValue* gtasa = nullptr;
    if (!positions || primitive.type != cgltf_primitive_type_triangles || !primitive.material ||
        !ParseGtasa(primitive.material->extras.data, storage, gtasa)) {
        error = "collision primitive without POSITION, triangles or a collision material";
        return false;
    }
    Face face = {};
    if (!Surface(*gtasa, face.material, error)) {
        return false;
    }
    face.light = Lighting(*gtasa);
    const cgltf_size count = primitive.indices ? primitive.indices->count : positions->count;
    for (cgltf_size i = 0; i + 2 < count; i += 3) {
        for (int c = 0; c < 3; ++c) {
            const cgltf_size index =
                primitive.indices ? cgltf_accessor_read_index(primitive.indices, i + c) : i + c;
            model::Vec3 p = {};
            cgltf_accessor_read_float(positions, index, &p.x, 3);
            Vertex vertex = {};
            if (!Compress(model::TransformPoint(world, model::GltfToGta(p)), vertex)) {
                error = "collision vertex beyond 255.99 m";
                return false;
            }
            face.corners[c] = Weld(set, vertex);
        }
        set.faces.push_back(face);
    }
    return true;
}

bool ReadNodes(const VehicleTree& tree, Collision& collision, std::string& error) {
    for (const DataNode& data : tree.collision) {
        core::JsonValue storage;
        const core::JsonValue* gtasa = nullptr;
        ParseGtasa(data.node->extras.data, storage, gtasa);
        const core::JsonValue* shape = gtasa ? gtasa->Find("collision") : nullptr;
        if (!shape) {
            continue;
        }
        if (shape->StringOr("shape", "") != "mesh") {
            if (!AddShape(*shape, data.world, collision, error)) {
                return false;
            }
            continue;
        }
        FaceSet& set = shape->StringOr("role", "") == "shadow" ? collision.shadow : collision.faces;
        for (cgltf_size p = 0; data.node->mesh && p < data.node->mesh->primitives_count; ++p) {
            if (!AddPrimitive(data.node->mesh->primitives[p], data.world, set, error)) {
                return false;
            }
        }
    }
    return true;
}

struct Bounds {
    model::Vec3 min;
    model::Vec3 max;
    model::Vec3 centre;
    float radius;
};

void Extend(Bounds& bounds, const model::Vec3& p, float margin) {
    bounds.min = {std::min(bounds.min.x, p.x - margin), std::min(bounds.min.y, p.y - margin),
                  std::min(bounds.min.z, p.z - margin)};
    bounds.max = {std::max(bounds.max.x, p.x + margin), std::max(bounds.max.y, p.y + margin),
                  std::max(bounds.max.z, p.z + margin)};
}

model::Vec3 Expand(const Vertex& v) {
    return {v[0] / kVertexScale, v[1] / kVertexScale, v[2] / kVertexScale};
}

// The root's collisionBounds, else the box around every shape and vertex and
// the sphere around that box.
Bounds ComputeBounds(const VehicleTree& tree, const Collision& collision) {
    core::JsonValue storage;
    const core::JsonValue* gtasa = nullptr;
    ParseGtasa(tree.nodes.front().node->extras.data, storage, gtasa);
    const core::JsonValue* given = gtasa ? gtasa->Find("collisionBounds") : nullptr;
    if (given) {
        return {ReadVec3(given->Find("min")), ReadVec3(given->Find("max")),
                ReadVec3(given->Find("center")),
                static_cast<float>(given->NumberOr("radius", 0.0))};
    }
    Bounds bounds = {{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}, {}, 0.0f};
    for (const Shape& sphere : collision.spheres) {
        Extend(bounds, sphere.a, sphere.radius);
    }
    for (const Shape& box : collision.boxes) {
        Extend(bounds, box.a, 0.0f);
        Extend(bounds, box.b, 0.0f);
    }
    for (const FaceSet* set : {&collision.faces, &collision.shadow}) {
        for (const Vertex& vertex : set->vertices) {
            Extend(bounds, Expand(vertex), 0.0f);
        }
    }
    bounds.centre = {(bounds.min.x + bounds.max.x) * 0.5f, (bounds.min.y + bounds.max.y) * 0.5f,
                     (bounds.min.z + bounds.max.z) * 0.5f};
    const model::Vec3 half = {bounds.max.x - bounds.centre.x, bounds.max.y - bounds.centre.y,
                              bounds.max.z - bounds.centre.z};
    bounds.radius = std::sqrt(half.x * half.x + half.y * half.y + half.z * half.z);
    return bounds;
}

class FileWriter {
public:
    explicit FileWriter(std::vector<uint8_t>& out) : out_(out) {}

    template <typename T>
    void Put(const T& value) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
        out_.insert(out_.end(), bytes, bytes + sizeof(T));
    }

    void Align() { out_.resize((out_.size() + 3) / 4 * 4, 0); }

    void PutAt(size_t position, uint32_t value) {
        std::memcpy(out_.data() + position, &value, sizeof(value));
    }

    // The file offset of a block about to be written, 0 for an empty one.
    uint32_t Offset(bool empty) const {
        return empty ? 0 : static_cast<uint32_t>(out_.size() - kOffsetBase);
    }

    size_t Size() const { return out_.size(); }

private:
    std::vector<uint8_t>& out_;
};

void WriteShapes(FileWriter& writer, const std::vector<Shape>& shapes, bool spheres) {
    for (const Shape& shape : shapes) {
        writer.Put(shape.a);
        if (spheres) {
            writer.Put(shape.radius);
        } else {
            writer.Put(shape.b);
        }
        writer.Put(shape.surface);
    }
}

// Vertices then faces; returns the two offsets.
std::pair<uint32_t, uint32_t> WriteFaceSet(FileWriter& writer, const FaceSet& set) {
    const uint32_t vertices = writer.Offset(set.vertices.empty());
    for (const Vertex& vertex : set.vertices) {
        writer.Put(vertex);
    }
    writer.Align();
    const uint32_t faces = writer.Offset(set.faces.empty());
    for (const Face& face : set.faces) {
        writer.Put(face);
    }
    return {vertices, faces};
}

void WriteFile(const Collision& collision, const Bounds& bounds, const std::string& modelName,
               std::vector<uint8_t>& file) {
    FileWriter writer(file);
    writer.Put(std::array<char, 4>{'C', 'O', 'L', '3'});
    writer.Put(uint32_t{0});
    std::array<char, kModelNameLength> name = {};
    std::memcpy(name.data(), modelName.c_str(), std::min(modelName.size(), name.size() - 1));
    writer.Put(name);
    writer.Put(uint16_t{0});
    writer.Put(bounds);
    writer.Put(static_cast<uint16_t>(collision.spheres.size()));
    writer.Put(static_cast<uint16_t>(collision.boxes.size()));
    writer.Put(static_cast<uint16_t>(collision.faces.faces.size()));
    writer.Put(uint16_t{0});
    const bool empty = collision.spheres.empty() && collision.boxes.empty() &&
                       collision.faces.faces.empty();
    const bool shadow = !collision.shadow.faces.empty();
    writer.Put((empty ? 0 : kFlagNotEmpty) | (shadow ? kFlagShadowMesh : 0));
    const size_t offsets = writer.Size();
    for (size_t i = 0; i < 9; ++i) {
        writer.Put(uint32_t{0});
    }
    writer.PutAt(offsets, writer.Offset(collision.spheres.empty()));
    WriteShapes(writer, collision.spheres, true);
    writer.PutAt(offsets + 4, writer.Offset(collision.boxes.empty()));
    WriteShapes(writer, collision.boxes, false);
    const auto [vertices, faces] = WriteFaceSet(writer, collision.faces);
    writer.PutAt(offsets + 12, vertices);
    writer.PutAt(offsets + 16, faces);
    writer.Align();
    writer.PutAt(offsets + 24, static_cast<uint32_t>(collision.shadow.faces.size()));
    const auto [shadowVertices, shadowFaces] = WriteFaceSet(writer, collision.shadow);
    writer.PutAt(offsets + 28, shadowVertices);
    writer.PutAt(offsets + 32, shadowFaces);
    writer.PutAt(kOffsetBase, static_cast<uint32_t>(writer.Size() - kSizeFieldEnd));
}

}  // namespace

bool BuildCollisionFile(const VehicleTree& tree,
                        const std::string& modelName, std::vector<uint8_t>& file,
                        std::string& error) {
    Collision collision;
    if (!ReadNodes(tree, collision, error)) {
        return false;
    }
    if (collision.spheres.empty() && collision.boxes.empty() && collision.faces.faces.empty()) {
        error = "no collision";
        return false;
    }
    WriteFile(collision, ComputeBounds(tree, collision), modelName, file);
    if (file.size() > game::kCollisionScratchSize) {
        error = "collision of " + std::to_string(file.size()) + " bytes exceeds the engine's " +
                std::to_string(game::kCollisionScratchSize);
        return false;
    }
    return true;
}

}  // namespace vehicle
