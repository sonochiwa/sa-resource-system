#include "collision/glb_collision.h"

#include "collision/face_groups.h"
#include "collision/glb_faces.h"
#include "collision/shape_placement.h"
#include "core/json.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace collision {
namespace {

constexpr float kVertexScale = 128.0f;
constexpr double kMaxByte = 255.0;

struct ShapeNode {
    const cgltf_node* node;
    model::Mat4 world;
};

const cgltf_node* FindRoot(const model::GltfDocument& document, std::string& error) {
    const cgltf_data& data = document.data();
    const cgltf_node* root = nullptr;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        if (document.Node(&data.nodes[i]).role != "root") {
            continue;
        }
        if (root) {
            error = "more than one node has role root";
            return nullptr;
        }
        root = &data.nodes[i];
    }
    if (!root) {
        error = "no node has role root";
    }
    return root;
}

// Collision nodes below the root, depth first with children in order; the
// children of a collision node are not shapes of the model.
void CollectShapes(const model::GltfDocument& document, const cgltf_node& node,
                   const model::Mat4& toRoot, std::vector<ShapeNode>& shapes) {
    for (cgltf_size i = 0; i < node.children_count; ++i) {
        const cgltf_node* child = node.children[i];
        if (document.Node(child).collision) {
            shapes.push_back(
                {child, model::GltfToGta(model::Multiply(toRoot, document.World(child)))});
        } else {
            CollectShapes(document, *child, toRoot, shapes);
        }
    }
}

bool ReadVec3(const core::JsonValue* value, std::array<float, 3>& out) {
    if (!value || !value->IsArray() || value->Items().size() != 3) {
        return false;
    }
    for (size_t i = 0; i < 3; ++i) {
        if (!value->Items()[i].IsNumber()) {
            return false;
        }
        out[i] = static_cast<float>(value->Items()[i].AsNumber(0.0));
    }
    return true;
}

bool ByteKey(const core::JsonValue& shape, const char* key, uint8_t& value, std::string& error) {
    const double number = shape.NumberOr(key, 0.0);
    if (number < 0 || number > kMaxByte || number != std::floor(number)) {
        error = std::string("collision ") + key + " is not a whole number from 0 to 255";
        return false;
    }
    value = static_cast<uint8_t>(number);
    return true;
}

bool ShapeSurface(const core::JsonValue& shape, const Rules& rules, Surface& surface,
                  std::string& error) {
    return ReadSurface(shape, rules.lighting, surface.material, surface.lighting, error) &&
           ByteKey(shape, "piece", surface.piece, error) &&
           ByteKey(shape, "light", surface.light, error);
}

bool AddShape(const ShapeNode& shape, const Rules& rules, Model& model, FaceMeshBuilder& faces,
              FaceMeshBuilder& shadow, std::string& error) {
    core::JsonValue storage;
    const core::JsonValue* gtasa = GtasaOf(shape.node->extras, storage);
    const core::JsonValue* collision = gtasa ? gtasa->Find("collision") : nullptr;
    const std::string kind = collision ? collision->StringOr("shape", "") : "";
    if (kind == "sphere") {
        Sphere sphere;
        model::Vec3 centre{};
        PlaceSphere(shape.world, static_cast<float>(collision->NumberOr("radius", 0.0)), centre,
                    sphere.radius);
        sphere.centre = {centre.x, centre.y, centre.z};
        model.spheres.push_back(sphere);
        return ShapeSurface(*collision, rules, model.spheres.back().surface, error);
    }
    if (kind == "box") {
        std::array<float, 3> size{};
        if (!ReadVec3(collision->Find("size"), size)) {
            error = "collision box without size";
            return false;
        }
        model::Vec3 min{};
        model::Vec3 max{};
        PlaceBox(shape.world, {size[0], size[1], size[2]}, min, max);
        model.boxes.push_back({{min.x, min.y, min.z}, {max.x, max.y, max.z}, {}});
        return ShapeSurface(*collision, rules, model.boxes.back().surface, error);
    }
    if (kind == "mesh") {
        FaceMeshBuilder& mesh = collision->StringOr("role", "") == "shadow" ? shadow : faces;
        return mesh.AddNode(*shape.node, shape.world, *collision, rules.lighting, error);
    }
    error = "collision shape '" + kind + "' is not a sphere, box or mesh";
    return false;
}

void Extend(std::array<float, 3>& min, std::array<float, 3>& max, const std::array<float, 3>& p,
            float radius) {
    for (size_t i = 0; i < 3; ++i) {
        min[i] = std::min(min[i], p[i] - radius);
        max[i] = std::max(max[i], p[i] + radius);
    }
}

// The box around every sphere, box and vertex, the shadow mesh's included,
// and the sphere around that box.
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
    for (const FaceMesh* mesh : {&model.faces, &model.shadow}) {
        for (const std::array<int16_t, 3>& v : mesh->vertices) {
            Extend(min, max, {v[0] / kVertexScale, v[1] / kVertexScale, v[2] / kVertexScale},
                   0.0f);
        }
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

// The root's collisionBounds, which give all four values or none.
bool ReadBounds(const cgltf_node& root, Model& model, bool& given, std::string& error) {
    core::JsonValue storage;
    const core::JsonValue* gtasa = GtasaOf(root.extras, storage);
    const core::JsonValue* bounds = gtasa ? gtasa->Find("collisionBounds") : nullptr;
    given = bounds != nullptr;
    if (!given) {
        return true;
    }
    const core::JsonValue* radius = bounds->Find("radius");
    if (!ReadVec3(bounds->Find("min"), model.boundsMin) ||
        !ReadVec3(bounds->Find("max"), model.boundsMax) ||
        !ReadVec3(bounds->Find("center"), model.sphereCentre) || !radius ||
        !radius->IsNumber()) {
        error = "collisionBounds needs min, max, center and radius";
        return false;
    }
    model.sphereRadius = static_cast<float>(radius->AsNumber(0.0));
    return true;
}

}  // namespace

bool BuildModel(const model::GltfDocument& document, const Rules& rules, Model& model,
                std::string& error) {
    const cgltf_node* root = FindRoot(document, error);
    if (!root) {
        return false;
    }
    std::vector<ShapeNode> shapes;
    CollectShapes(document, *root, model::InverseAffine(document.World(root)), shapes);
    FaceMeshBuilder faces(model.faces);
    FaceMeshBuilder shadow(model.shadow);
    for (const ShapeNode& shape : shapes) {
        if (!AddShape(shape, rules, model, faces, shadow, error)) {
            return false;
        }
    }
    if (rules.required && model.spheres.empty() && model.boxes.empty() &&
        model.faces.faces.empty()) {
        error = "no collision spheres, boxes or faces";
        return false;
    }
    model.groups = GroupFaces(model.faces);
    bool given = false;
    if (!ReadBounds(*root, model, given, error)) {
        return false;
    }
    if (!given) {
        ComputeBounds(model);
    }
    return true;
}

}  // namespace collision
