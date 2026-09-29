#include "collision/glb_collision.h"

#include "collision/shape_placement.h"
#include "core/json.h"
#include "object/object_tree.h"
#include "vehicle/surface_names.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace collision {
namespace {

// COL2 and later store vertices as int16 with 7 fraction bits.
constexpr float kVertexScale = 128.0f;
constexpr float kVertexLimit = 32767.0f;
// Lighting defaults of world objects (format.md 8): day 15, night 0.
constexpr uint8_t kDefaultDay = 15;
constexpr uint8_t kDefaultNight = 0;

const core::JsonValue* GtasaOf(const cgltf_extras& extras, core::JsonValue& storage) {
    std::string error;
    if (!extras.data || !core::ParseJson(extras.data, std::strlen(extras.data), storage, error)) {
        return nullptr;
    }
    return storage.Find("gtasa");
}

bool ReadVec3(const core::JsonValue* value, std::array<float, 3>& out) {
    if (!value || !value->IsArray() || value->Items().size() != 3) {
        return false;
    }
    for (size_t i = 0; i < 3; ++i) {
        out[i] = static_cast<float>(value->Items()[i].AsNumber(0.0));
    }
    return true;
}

uint8_t Lighting(const core::JsonValue& owner) {
    const core::JsonValue* lighting = owner.Find("lighting");
    const double day = lighting ? lighting->NumberOr("day", kDefaultDay) : kDefaultDay;
    const double night = lighting ? lighting->NumberOr("night", kDefaultNight) : kDefaultNight;
    const int packed = (static_cast<int>(day) & 0xF) | (static_cast<int>(night) & 0xF) << 4;
    return static_cast<uint8_t>(packed);
}

bool Material(const core::JsonValue& owner, uint8_t& material, std::string& error) {
    const std::string name = owner.StringOr("surface", "DEFAULT");
    const int index = vehicle::SurfaceIndex(name);
    if (index < 0) {
        error = "unknown collision surface " + name;
        return false;
    }
    material = static_cast<uint8_t>(index);
    return true;
}

bool ShapeSurface(const core::JsonValue& shape, Surface& surface, std::string& error) {
    surface.lighting = Lighting(shape);
    surface.piece = static_cast<uint8_t>(shape.NumberOr("piece", 0.0));
    surface.light = static_cast<uint8_t>(shape.NumberOr("light", 0.0));
    return Material(shape, surface.material, error);
}

std::array<float, 3> ToArray(const model::Vec3& v) {
    return {v.x, v.y, v.z};
}

bool FixedPoint(const model::Vec3& v, std::array<int16_t, 3>& out) {
    const float components[] = {v.x, v.y, v.z};
    for (size_t i = 0; i < 3; ++i) {
        const float scaled = std::round(components[i] * kVertexScale);
        if (std::fabs(scaled) > kVertexLimit) {
            return false;
        }
        out[i] = static_cast<int16_t>(scaled);
    }
    return true;
}

bool AddPrimitive(const cgltf_primitive& primitive, const model::Mat4& world, FaceMesh& mesh,
                  std::map<const cgltf_accessor*, size_t>& bases, std::string& error) {
    const cgltf_accessor* positions = nullptr;
    for (cgltf_size i = 0; i < primitive.attributes_count; ++i) {
        if (primitive.attributes[i].type == cgltf_attribute_type_position) {
            positions = primitive.attributes[i].data;
        }
    }
    if (!positions || !primitive.indices || primitive.type != cgltf_primitive_type_triangles) {
        error = "collision mesh primitive without positions, indices or triangles";
        return false;
    }
    auto [base, added] = bases.emplace(positions, mesh.vertices.size());
    if (added) {
        for (cgltf_size i = 0; i < positions->count; ++i) {
            model::Vec3 point{};
            cgltf_accessor_read_float(positions, i, &point.x, 3);
            std::array<int16_t, 3> vertex{};
            if (!FixedPoint(model::TransformPoint(world, model::GltfToGta(point)), vertex)) {
                error = "collision vertex beyond 255.99 m of the model origin";
                return false;
            }
            mesh.vertices.push_back(vertex);
        }
    }
    Face face;
    core::JsonValue storage;
    const core::JsonValue* gtasa =
        primitive.material ? GtasaOf(primitive.material->extras, storage) : nullptr;
    const core::JsonValue empty;
    face.lighting = Lighting(gtasa ? *gtasa : empty);
    if (!Material(gtasa ? *gtasa : empty, face.material, error)) {
        return false;
    }
    for (cgltf_size i = 0; i + 2 < primitive.indices->count; i += 3) {
        for (size_t corner = 0; corner < 3; ++corner) {
            const size_t index =
                base->second + cgltf_accessor_read_index(primitive.indices, i + corner);
            face.corners[corner] = static_cast<uint16_t>(index);
        }
        mesh.faces.push_back(face);
    }
    return true;
}

void Extend(std::array<float, 3>& min, std::array<float, 3>& max, const std::array<float, 3>& p,
            float radius) {
    for (size_t i = 0; i < 3; ++i) {
        min[i] = std::min(min[i], p[i] - radius);
        max[i] = std::max(max[i], p[i] + radius);
    }
}

// Bounds around every shape when the root carries no collisionBounds.
void ComputeBounds(Model& model) {
    std::array<float, 3> min = {1e30f, 1e30f, 1e30f};
    std::array<float, 3> max = {-1e30f, -1e30f, -1e30f};
    for (const Sphere& sphere : model.spheres) {
        Extend(min, max, sphere.centre, sphere.radius);
    }
    for (const Box& box : model.boxes) {
        Extend(min, max, box.min, 0.0f);
        Extend(min, max, box.max, 0.0f);
    }
    for (const std::array<int16_t, 3>& v : model.faces.vertices) {
        Extend(min, max, {v[0] / kVertexScale, v[1] / kVertexScale, v[2] / kVertexScale}, 0.0f);
    }
    if (min[0] > max[0]) {
        min = max = {0.0f, 0.0f, 0.0f};
    }
    model.boundsMin = min;
    model.boundsMax = max;
    float squared = 0.0f;
    for (size_t i = 0; i < 3; ++i) {
        model.sphereCentre[i] = (min[i] + max[i]) * 0.5f;
        const float half = (max[i] - min[i]) * 0.5f;
        squared += half * half;
    }
    model.sphereRadius = std::sqrt(squared);
}

bool ReadBounds(const model::GltfDocument& document, Model& model) {
    const cgltf_data& data = document.data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        if (document.Node(&data.nodes[i]).role != "root") {
            continue;
        }
        core::JsonValue storage;
        const core::JsonValue* gtasa = GtasaOf(data.nodes[i].extras, storage);
        const core::JsonValue* bounds = gtasa ? gtasa->Find("collisionBounds") : nullptr;
        if (!bounds || !ReadVec3(bounds->Find("min"), model.boundsMin) ||
            !ReadVec3(bounds->Find("max"), model.boundsMax) ||
            !ReadVec3(bounds->Find("center"), model.sphereCentre)) {
            return false;
        }
        model.sphereRadius = static_cast<float>(bounds->NumberOr("radius", 0.0));
        return true;
    }
    return false;
}

bool AddNode(const object::DataNode& node, Model& model,
             std::map<const cgltf_accessor*, size_t>& bases, std::string& error) {
    core::JsonValue storage;
    const core::JsonValue* gtasa = GtasaOf(node.node->extras, storage);
    const core::JsonValue* shape = gtasa ? gtasa->Find("collision") : nullptr;
    if (!shape) {
        return true;
    }
    const std::string kind = shape->StringOr("shape", "");
    if (kind == "sphere") {
        Sphere sphere;
        model::Vec3 centre = {};
        PlaceSphere(node.world, static_cast<float>(shape->NumberOr("radius", 0.0)), centre,
                    sphere.radius);
        sphere.centre = ToArray(centre);
        model.spheres.push_back(sphere);
        return ShapeSurface(*shape, model.spheres.back().surface, error);
    }
    if (kind == "box") {
        Box box;
        std::array<float, 3> size{};
        if (!ReadVec3(shape->Find("size"), size)) {
            error = "collision box without size";
            return false;
        }
        model::Vec3 min = {};
        model::Vec3 max = {};
        PlaceBox(node.world, {size[0], size[1], size[2]}, min, max);
        box.min = ToArray(min);
        box.max = ToArray(max);
        model.boxes.push_back(box);
        return ShapeSurface(*shape, model.boxes.back().surface, error);
    }
    if (kind == "mesh" && node.node->mesh) {
        FaceMesh& mesh = shape->StringOr("role", "") == "shadow" ? model.shadow : model.faces;
        for (cgltf_size i = 0; i < node.node->mesh->primitives_count; ++i) {
            if (!AddPrimitive(node.node->mesh->primitives[i], node.world, mesh, bases, error)) {
                return false;
            }
        }
        return true;
    }
    error = "collision shape '" + kind + "' is not a sphere, box or mesh";
    return false;
}

}  // namespace

bool ReadGlbCollision(const model::GltfDocument& document, Model& model, std::string& error) {
    object::ObjectTree tree;
    if (!object::BuildObjectTree(document, object::ModelKind::kAtomic, std::string(), tree,
                                 error)) {
        return false;
    }
    std::map<const cgltf_accessor*, size_t> faceBases;
    std::map<const cgltf_accessor*, size_t> shadowBases;
    for (const object::DataNode& node : tree.collisions) {
        core::JsonValue storage;
        const core::JsonValue* gtasa = GtasaOf(node.node->extras, storage);
        const core::JsonValue* shape = gtasa ? gtasa->Find("collision") : nullptr;
        const bool shadow = shape && shape->StringOr("role", "") == "shadow";
        if (!AddNode(node, model, shadow ? shadowBases : faceBases, error)) {
            return false;
        }
    }
    if (!ReadBounds(document, model)) {
        ComputeBounds(model);
    }
    return true;
}

}  // namespace collision
