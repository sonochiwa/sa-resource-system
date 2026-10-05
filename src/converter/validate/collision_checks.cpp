#include "converter/validate/collision_checks.h"

#include "collision/col_entry.h"
#include "collision/glb_collision.h"
#include "collision/shape_placement.h"
#include "converter/validate/mesh_checks.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace validate {
namespace {

// The loader stores collision vertices in int16 steps of 1/128 m, the nearest
// step of each (collision::FaceMeshBuilder).
constexpr float kVertexScale = 128.0f;
constexpr float kVertexLimit = 32767.0f;
constexpr float kIdentityTolerance = 1e-4f;

bool IsIdentityBasis(const model::Mat4& m) {
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            const float expected = column == row ? 1.0f : 0.0f;
            if (std::fabs(m.m[column * 4 + row] - expected) > kIdentityTolerance) {
                return false;
            }
        }
    }
    return true;
}

bool OutOfRange(float coordinate) {
    return std::fabs(std::round(coordinate * kVertexScale)) > kVertexLimit;
}

bool CollisionMaterial(const GlbCheck& glb, const cgltf_material* material) {
    const core::JsonValue* gtasa = material ? glb.MaterialGtasa(material) : nullptr;
    return gtasa && gtasa->IsObject() && gtasa->Find("surface");
}

void CheckCollisionMesh(const GlbCheck& glb, const cgltf_node* node) {
    if (!node->mesh) {
        glb.Out().Error(glb.Node(node), "collision shape mesh on a node without a mesh",
                        "put the collision object on the mesh object, or use shape sphere or box");
        return;
    }
    const model::Mat4 world = glb.World(node);
    bool reported = false;
    for (cgltf_size p = 0; p < node->mesh->primitives_count; ++p) {
        const cgltf_primitive& primitive = node->mesh->primitives[p];
        if (!CollisionMaterial(glb, primitive.material)) {
            glb.Out().Error(glb.Node(node),
                            "collision primitive " + std::to_string(p) + " has no collision "
                                                                         "material",
                            "give every face a material with a surface (Resource System panel, "
                            "material: Surface)");
        }
        if (primitive.type != cgltf_primitive_type_triangles) {
            glb.Out().Error(glb.Node(node), "collision primitive " + std::to_string(p) +
                                                " is not a triangle list");
        }
        for (cgltf_size a = 0; a < primitive.attributes_count && !reported; ++a) {
            const cgltf_accessor* positions = primitive.attributes[a].data;
            if (primitive.attributes[a].type != cgltf_attribute_type_position) {
                continue;
            }
            for (cgltf_size i = 0; i < positions->count && !reported; ++i) {
                model::Vec3 p3 = {};
                cgltf_accessor_read_float(positions, i, &p3.x, 3);
                const model::Vec3 v = model::TransformPoint(world, model::GltfToGta(p3));
                if (OutOfRange(v.x) || OutOfRange(v.y) || OutOfRange(v.z)) {
                    glb.Out().Error(glb.Node(node), "collision vertex beyond 255.99 m of the "
                                                    "model origin",
                                    "keep collision within 255 m of the root or split the model");
                    reported = true;
                }
            }
        }
    }
}

void CheckShape(const GlbCheck& glb, const cgltf_node* node, const core::JsonValue& collision) {
    const std::string shape = collision.StringOr("shape", "");
    if (shape == "mesh") {
        CheckCollisionMesh(glb, node);
        return;
    }
    if (node->mesh) {
        glb.Out().Warning(glb.Node(node), "the mesh of a collision " + shape + " is ignored",
                          "use an empty for spheres and boxes");
    }
    // The loader's placement (format.md 11): the engine's spheres have one
    // radius and its boxes follow the model axes.
    const model::Mat4 world = glb.World(node);
    model::Vec3 a = {};
    model::Vec3 b = {};
    float radius = 0.0f;
    if (shape == "sphere" && !::collision::PlaceSphere(world, 1.0f, a, radius)) {
        glb.Out().Error(glb.Node(node), "collision sphere scaled differently along its axes; "
                                        "the game's spheres have one radius (the loader takes "
                                        "the largest)",
                        "scale the sphere evenly, or use a collision mesh");
    }
    if (shape == "box" && !::collision::PlaceBox(world, {1.0f, 1.0f, 1.0f}, a, b)) {
        glb.Out().Error(glb.Node(node), "collision box turned off the model axes; the game's "
                                        "boxes follow the model axes (the loader takes the box "
                                        "around the turned one)",
                        "turn the box only by right angles, or use a collision mesh");
    }
}

}  // namespace

void CheckCollision(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        const core::JsonValue* gtasa = glb.NodeGtasa(node);
        const core::JsonValue* collision = gtasa ? gtasa->Find("collision") : nullptr;
        if (collision && collision->IsObject() && glb.InModel(node)) {
            CheckShape(glb, node, *collision);
        }
    }
}

void CheckWorldObjectCollision(const GlbCheck& glb) {
    if (glb.Out().AssetHasErrors()) {
        return;
    }
    ::collision::Model model;
    std::vector<uint8_t> bytes;
    std::string error;
    // The entry's name is checked with the asset data (21 characters).
    if (!::collision::BuildModel(glb.Document(), ::collision::kWorldObjectRules, model, error) ||
        !::collision::WriteCol3(std::string(), 0, model, bytes, error)) {
        glb.Out().Error(glb.File(), "the loader rejects the collision: " + error,
                        "keep the collision within the limits of format.md section 11");
    }
}

size_t CountCollisionNodes(const GlbCheck& glb) {
    size_t count = 0;
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        count += glb.InModel(&data.nodes[i]) && IsCollisionNode(glb, &data.nodes[i]);
    }
    return count;
}

void CheckEffects(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        if (!glb.InModel(node)) {
            continue;
        }
        const model::NodeExtras& extras = glb.Document().Node(node);
        if (node->light && !extras.corona) {
            glb.Out().Warning(glb.Node(node), "light without corona data is ignored",
                              "add corona settings in the Resource System panel, or delete the "
                              "light");
        }
        if (extras.corona && !node->light) {
            glb.Out().Error(glb.Node(node), "corona without a light on the same node",
                            "add a point or spot light to this node; its colour is the corona "
                            "colour");
        }
        if ((extras.effect || extras.corona) && !IsIdentityBasis(glb.World(node))) {
            glb.Out().Warning(glb.Node(node), "effects use the node position only; rotation and "
                                              "scale are ignored",
                              "clear the rotation and scale; directions and sizes are fields "
                              "of the effect");
        }
    }
}

}  // namespace validate
