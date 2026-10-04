#include "collision/glb_faces.h"

#include "vehicle/surface_names.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace collision {
namespace {

// COL2 and later store vertices as int16 with 7 fraction bits; the corner
// of a face takes the nearest step.
constexpr float kVertexScale = 128.0f;
constexpr float kVertexLimit = 32767.0f;
constexpr size_t kMaxVertices = 0x10000;
constexpr int kMaxBrightness = 15;

using Triangle = std::array<uint16_t, 3>;

struct Primitive {
    std::vector<Triangle> triangles;
    uint8_t material = 0;
    uint8_t lighting = 0;
};

bool Brightness(const core::JsonValue& lighting, const char* key, int fallback, int& value,
                std::string& error) {
    const double number = lighting.NumberOr(key, fallback);
    if (number < 0 || number > kMaxBrightness || number != std::floor(number)) {
        error = std::string("collision lighting ") + key + " is not a whole number from 0 to 15";
        return false;
    }
    value = static_cast<int>(number);
    return true;
}

// [primitive, count] runs of the faceOrder key.
bool OrderRuns(const core::JsonValue& order, std::vector<std::pair<size_t, size_t>>& runs) {
    if (!order.IsArray()) {
        return false;
    }
    for (const core::JsonValue& run : order.Items()) {
        if (!run.IsArray() || run.Items().size() != 2) {
            return false;
        }
        const double primitive = run.Items()[0].AsNumber(-1.0);
        const double count = run.Items()[1].AsNumber(-1.0);
        if (primitive < 0 || count < 1 || primitive != std::floor(primitive) ||
            count != std::floor(count)) {
            return false;
        }
        runs.push_back({static_cast<size_t>(primitive), static_cast<size_t>(count)});
    }
    return true;
}

// The faces of the primitives in the engine's order: the runs of faceOrder,
// each taking the next triangles of its primitive, which together take
// every triangle once; without the key, primitive by primitive.
bool OrderFaces(const std::vector<Primitive>& primitives, const core::JsonValue* order,
                std::vector<Face>& faces, std::string& error) {
    std::vector<std::pair<size_t, size_t>> runs;
    if (!order) {
        for (size_t p = 0; p < primitives.size(); ++p) {
            runs.push_back({p, primitives[p].triangles.size()});
        }
    } else if (!OrderRuns(*order, runs)) {
        error = "faceOrder is not a list of [primitive, count] pairs";
        return false;
    }
    std::vector<size_t> taken(primitives.size(), 0);
    for (const auto& [p, count] : runs) {
        if (p >= primitives.size() || taken[p] + count > primitives[p].triangles.size()) {
            error = "faceOrder does not match the triangles of the mesh";
            return false;
        }
        for (size_t i = taken[p]; i < taken[p] + count; ++i) {
            faces.push_back({primitives[p].triangles[i], primitives[p].material,
                             primitives[p].lighting});
        }
        taken[p] += count;
    }
    for (size_t p = 0; p < primitives.size(); ++p) {
        if (taken[p] != primitives[p].triangles.size()) {
            error = "faceOrder does not match the triangles of the mesh";
            return false;
        }
    }
    return true;
}

}  // namespace

const core::JsonValue* GtasaOf(const cgltf_extras& extras, core::JsonValue& storage) {
    std::string error;
    if (!extras.data || !core::ParseJson(extras.data, std::strlen(extras.data), storage, error)) {
        return nullptr;
    }
    return storage.Find("gtasa");
}

bool ReadSurface(const core::JsonValue& owner, uint8_t defaultLighting, uint8_t& material,
                 uint8_t& lighting, std::string& error) {
    const std::string name = owner.StringOr("surface", "DEFAULT");
    const int index = vehicle::SurfaceIndex(name);
    if (index < 0) {
        error = "unknown collision surface " + name;
        return false;
    }
    material = static_cast<uint8_t>(index);
    int day = defaultLighting & 0xF;
    int night = defaultLighting >> 4;
    if (const core::JsonValue* given = owner.Find("lighting")) {
        if (!Brightness(*given, "day", day, day, error) ||
            !Brightness(*given, "night", night, night, error)) {
            return false;
        }
    }
    lighting = static_cast<uint8_t>(day | night << 4);
    return true;
}

bool FaceMeshBuilder::Corner(const model::Vec3& point, uint16_t& index, std::string& error) {
    std::array<int16_t, 3> vertex{};
    const float components[] = {point.x, point.y, point.z};
    for (size_t i = 0; i < 3; ++i) {
        const float scaled = std::round(components[i] * kVertexScale);
        if (std::fabs(scaled) > kVertexLimit) {
            error = "collision vertex " + std::to_string(components[i]) +
                    " m from the model origin; the game stores at most 255.99 m";
            return false;
        }
        vertex[i] = static_cast<int16_t>(scaled);
    }
    const auto found = welded_.find(vertex);
    if (found != welded_.end()) {
        index = found->second;
        return true;
    }
    if (mesh_.vertices.size() == kMaxVertices) {
        error = "more than 65536 distinct collision vertices; faces name at most 65536";
        return false;
    }
    index = static_cast<uint16_t>(mesh_.vertices.size());
    mesh_.vertices.push_back(vertex);
    welded_.emplace(vertex, index);
    return true;
}

bool FaceMeshBuilder::AddNode(const cgltf_node& node, const model::Mat4& world,
                              const core::JsonValue& shape, uint8_t defaultLighting,
                              std::string& error) {
    if (!node.mesh) {
        error = "collision mesh node without a mesh";
        return false;
    }
    std::vector<Primitive> primitives(node.mesh->primitives_count);
    for (cgltf_size p = 0; p < node.mesh->primitives_count; ++p) {
        const cgltf_primitive& primitive = node.mesh->primitives[p];
        const cgltf_accessor* positions = nullptr;
        for (cgltf_size a = 0; a < primitive.attributes_count; ++a) {
            if (primitive.attributes[a].type == cgltf_attribute_type_position) {
                positions = primitive.attributes[a].data;
            }
        }
        core::JsonValue storage;
        const core::JsonValue* gtasa =
            primitive.material ? GtasaOf(primitive.material->extras, storage) : nullptr;
        const std::string what = "collision primitive " + std::to_string(p);
        if (!positions || primitive.type != cgltf_primitive_type_triangles) {
            error = what + " is not a triangle list with positions";
            return false;
        }
        if (!gtasa || !gtasa->Find("surface")) {
            error = what + " has no collision material (a material with a surface)";
            return false;
        }
        if (!ReadSurface(*gtasa, defaultLighting, primitives[p].material,
                         primitives[p].lighting, error)) {
            return false;
        }
        const cgltf_size count = primitive.indices ? primitive.indices->count : positions->count;
        for (cgltf_size i = 0; i + 2 < count; i += 3) {
            Triangle triangle{};
            for (size_t c = 0; c < 3; ++c) {
                const cgltf_size index =
                    primitive.indices ? cgltf_accessor_read_index(primitive.indices, i + c)
                                      : i + c;
                model::Vec3 point{};
                cgltf_accessor_read_float(positions, index, &point.x, 3);
                if (!Corner(model::TransformPoint(world, model::GltfToGta(point)), triangle[c],
                            error)) {
                    return false;
                }
            }
            primitives[p].triangles.push_back(triangle);
        }
    }
    std::vector<Face> faces;
    if (!OrderFaces(primitives, shape.Find("faceOrder"), faces, error)) {
        return false;
    }
    mesh_.faces.insert(mesh_.faces.end(), faces.begin(), faces.end());
    return true;
}

}  // namespace collision
