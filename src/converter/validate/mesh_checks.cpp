#include "converter/validate/mesh_checks.h"

#include <map>
#include <set>

namespace validate {
namespace {

constexpr size_t kMaxVertices = 65535;
// A RenderWare geometry holds eight UV sets (rpMAXTEXCOORDS).
constexpr int kMaxUvSets = 8;
constexpr int kMaxInfluenceSets = 1;
constexpr int kWeightComponents = 4;

bool IsTriangles(cgltf_primitive_type type) {
    return type == cgltf_primitive_type_triangles ||
           type == cgltf_primitive_type_triangle_strip ||
           type == cgltf_primitive_type_triangle_fan;
}

bool HasNonZeroWeights(const cgltf_accessor* weights) {
    float values[kWeightComponents] = {};
    for (cgltf_size i = 0; i < weights->count; ++i) {
        if (!cgltf_accessor_read_float(weights, i, values, kWeightComponents)) {
            return false;
        }
        for (float value : values) {
            if (value > 0.0f) {
                return true;
            }
        }
    }
    return false;
}

void CheckColour(const GlbCheck& glb, const cgltf_mesh* mesh, const cgltf_attribute& attribute) {
    if (attribute.data->component_type == cgltf_component_type_r_8u) {
        glb.Out().Error(glb.Mesh(mesh),
                        std::string(attribute.name) + " is stored as 8-bit; one linear 8-bit "
                                                      "step near black spans up to 13 sRGB steps",
                        "convert the colour attribute to Color (float) in Blender (Color "
                        "Attributes > Convert Color Attribute) and export again");
    }
}

void CheckAttribute(const GlbCheck& glb, const cgltf_mesh* mesh,
                    const cgltf_attribute& attribute) {
    const std::string name = attribute.name ? attribute.name : "";
    switch (attribute.type) {
    case cgltf_attribute_type_color:
        if (attribute.index == 0) {
            CheckColour(glb, mesh, attribute);
        } else {
            glb.Out().Warning(glb.Mesh(mesh), name + " is ignored",
                              "turn off 'Export all vertex colors'; night colours belong in "
                              "_NIGHT_COLOR");
        }
        break;
    case cgltf_attribute_type_texcoord:
        if (attribute.index >= kMaxUvSets) {
            glb.Out().Warning(glb.Mesh(mesh),
                              name + " is ignored; a geometry holds eight UV sets",
                              "remove the extra UV maps");
        }
        break;
    case cgltf_attribute_type_weights:
        if (attribute.index >= kMaxInfluenceSets && HasNonZeroWeights(attribute.data)) {
            glb.Out().Error(glb.Mesh(mesh), "more than 4 bone influences per vertex (" + name +
                                                " has weights)",
                            "limit the weights to 4 per vertex (Weights > Limit Total) and "
                            "export with 4 influences");
        }
        break;
    case cgltf_attribute_type_tangent:
        glb.Out().Info(glb.Mesh(mesh), "TANGENT is ignored");
        break;
    default:
        if (name == "_NIGHT_COLOR") {
            CheckColour(glb, mesh, attribute);
        }
        break;
    }
}

// The vertices one mesh becomes: primitives that read the same accessors
// share one copy, as the loader appends them.
size_t VertexCount(const cgltf_mesh* mesh) {
    std::set<const cgltf_accessor*> positions;
    size_t count = 0;
    for (cgltf_size p = 0; p < mesh->primitives_count; ++p) {
        const cgltf_primitive& primitive = mesh->primitives[p];
        for (cgltf_size a = 0; a < primitive.attributes_count; ++a) {
            const cgltf_attribute& attribute = primitive.attributes[a];
            if (attribute.type == cgltf_attribute_type_position &&
                positions.insert(attribute.data).second) {
                count += attribute.data->count;
            }
        }
    }
    return count;
}

void CheckPrimitives(const GlbCheck& glb, const cgltf_mesh* mesh, bool collision) {
    for (cgltf_size p = 0; p < mesh->primitives_count; ++p) {
        const cgltf_primitive& primitive = mesh->primitives[p];
        if (!IsTriangles(primitive.type)) {
            glb.Out().Error(glb.Mesh(mesh), "primitive " + std::to_string(p) +
                                                " is made of points or lines",
                            "delete loose vertices and edges or make faces of them");
        }
        bool position = false;
        for (cgltf_size a = 0; a < primitive.attributes_count; ++a) {
            position = position || primitive.attributes[a].type == cgltf_attribute_type_position;
            CheckAttribute(glb, mesh, primitive.attributes[a]);
        }
        if (!position) {
            glb.Out().Error(glb.Mesh(mesh), "primitive " + std::to_string(p) + " has no POSITION");
        }
        if (primitive.targets_count > 0) {
            glb.Out().Warning(glb.Mesh(mesh), "morph targets (shape keys) are ignored",
                              "apply or delete the shape keys");
        }
        const cgltf_material* material = primitive.material;
        const core::JsonValue* gtasa = material ? glb.MaterialGtasa(material) : nullptr;
        if (!collision && gtasa && gtasa->Find("surface")) {
            glb.Out().Warning(glb.Mesh(mesh), "render mesh uses the collision material " +
                                                  glb.Material(material),
                              "collision materials (with a surface) belong on collision meshes");
        }
    }
    if (VertexCount(mesh) > kMaxVertices) {
        glb.Out().Error(glb.Mesh(mesh),
                        std::to_string(VertexCount(mesh)) + " vertices; a geometry holds at "
                                                            "most 65535",
                        "split the mesh into several objects");
    }
}

}  // namespace

bool IsCollisionNode(const GlbCheck& glb, const cgltf_node* node) {
    return glb.Document().Node(node).collision;
}

void CheckMeshes(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    // Keyed by mesh index so the report follows the file's order.
    std::map<size_t, bool> meshes;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        if (node->mesh && (glb.InModel(node) || !glb.Root())) {
            meshes.emplace(cgltf_mesh_index(&data, node->mesh), IsCollisionNode(glb, node));
        }
    }
    for (const auto& [mesh, collision] : meshes) {
        CheckPrimitives(glb, &data.meshes[mesh], collision);
    }
}

}  // namespace validate
