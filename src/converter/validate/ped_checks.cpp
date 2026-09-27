#include "converter/validate/model_checks.h"

#include "converter/validate/schema_text.h"
#include "model/mesh_data.h"
#include "ped/ped_bones.h"
#include "ped/ped_skeleton.h"
#include "ped/skin_stream.h"

#include <map>
#include <string>
#include <vector>

namespace validate {
namespace {

constexpr size_t kMaxVertices = 65535;

const ped::StockBone* FindBone(int32_t id) {
    const int index = ped::StockBoneIndex(id);
    return index < 0 ? nullptr : &ped::kStockBones[static_cast<size_t>(index)];
}

// The vanilla frame name without its leading spaces.
std::string BoneName(const ped::StockBone& bone) {
    std::string name = bone.name;
    name.erase(0, name.find_first_not_of(' '));
    return name;
}

// The boneId of a node, or -1.
int32_t BoneIdOf(const GlbCheck& glb, const cgltf_node* node) {
    return glb.Document().Node(node).boneId;
}

// The joints by bone ID, with unknown and repeated IDs and missing bones
// named; the loader's own check (PedSkeleton) only reports the first.
void CheckJoints(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    std::map<int32_t, const cgltf_node*> joints;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        const int32_t id = BoneIdOf(glb, node);
        if (id < 0 || !glb.InModel(node)) {
            continue;
        }
        const ped::StockBone* bone = FindBone(id);
        if (!bone) {
            glb.Out().Error(glb.Node(node), "boneId " + std::to_string(id) +
                                                " is not a bone of the ped skeleton",
                            "use the 32 bone IDs of the stock skeleton (format.md 6.1)");
            continue;
        }
        const auto [found, inserted] = joints.emplace(id, node);
        if (!inserted) {
            glb.Out().Error(glb.Node(node), "boneId " + std::to_string(id) + " (" +
                                                BoneName(*bone) + ") is also on " +
                                                glb.Node(found->second),
                            "give every joint its own bone ID");
        }
    }
    std::vector<std::string> missing;
    for (const ped::StockBone& bone : ped::kStockBones) {
        if (joints.count(bone.boneId) == 0) {
            missing.push_back(std::to_string(bone.boneId) + " " + BoneName(bone));
        }
    }
    if (!missing.empty()) {
        glb.Out().Error(glb.File(), "the skeleton lacks bone IDs " + Join(missing, ", "),
                        "every ped needs all 32 stock bones; import a vanilla ped and keep its "
                        "armature");
    }
}

size_t SkinnedMeshes(const GlbCheck& glb) {
    size_t count = 0;
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        count += data.nodes[i].mesh && data.nodes[i].skin;
    }
    return count;
}

// Positions, primitive layout and index buffers of one body-shape mesh.
struct ShapeLayout {
    std::vector<size_t> vertexCounts;
    std::vector<int> modes;
    std::vector<const cgltf_material*> materials;
    std::vector<std::vector<uint32_t>> indices;
};

ShapeLayout LayoutOf(const cgltf_mesh* mesh) {
    ShapeLayout layout;
    for (cgltf_size p = 0; p < mesh->primitives_count; ++p) {
        const cgltf_primitive& primitive = mesh->primitives[p];
        size_t vertices = 0;
        for (cgltf_size a = 0; a < primitive.attributes_count; ++a) {
            if (primitive.attributes[a].type == cgltf_attribute_type_position) {
                vertices = primitive.attributes[a].data->count;
            }
        }
        std::vector<uint32_t> indices;
        for (cgltf_size i = 0; primitive.indices && i < primitive.indices->count; ++i) {
            indices.push_back(static_cast<uint32_t>(cgltf_accessor_read_index(primitive.indices,
                                                                              i)));
        }
        layout.vertexCounts.push_back(vertices);
        layout.modes.push_back(static_cast<int>(primitive.type));
        layout.materials.push_back(primitive.material);
        layout.indices.push_back(std::move(indices));
    }
    return layout;
}

void CompareShapes(const GlbCheck& glb, const cgltf_node* normal, const cgltf_node* other) {
    const ShapeLayout a = LayoutOf(normal->mesh);
    const ShapeLayout b = LayoutOf(other->mesh);
    const char* problem = nullptr;
    if (a.vertexCounts != b.vertexCounts) {
        problem = "its vertex count differs from";
    } else if (a.modes != b.modes || a.materials != b.materials) {
        problem = "its primitive layout (count, mode, material) differs from";
    } else if (a.indices != b.indices) {
        problem = "its index buffer differs from";
    }
    if (problem) {
        glb.Out().Error(glb.Node(other), std::string(problem) + " " + glb.Node(normal),
                        "the three body shapes must share vertex order and triangles: edit "
                        "positions only, or rebuild fat and ripped from normal");
    }
}

// The loader's ped steps (ped_loader.cpp): skeleton plan, the skinned mesh
// appended and welded, the Skin PLG data. Skipped messages the checks above
// already explained.
void CheckPedPipeline(const GlbCheck& glb) {
    const bool quiet = glb.Out().AssetHasErrors();
    ped::SkeletonPlan plan;
    std::string error;
    if (!ped::PlanSkeleton(glb.Document(), glb.Subject().modelName, plan, error)) {
        if (!quiet) {
            glb.Out().Error(glb.File(), "the loader rejects the ped: " + error,
                            "keep one skinned mesh on the 32 stock joints, parented like the "
                            "stock skeleton");
        }
        return;
    }
    model::MeshData mesh;
    std::vector<uint8_t> skin;
    if (!model::AppendMesh(glb.Document(), plan.meshNode->mesh, model::Identity(), mesh, error)) {
        glb.Out().Error(glb.Node(plan.meshNode), "the loader rejects the mesh: " + error);
        return;
    }
    model::WeldVertices(mesh);
    if (mesh.positions.size() > kMaxVertices) {
        glb.Out().Error(glb.Node(plan.meshNode),
                        std::to_string(mesh.positions.size()) +
                            " vertices; a geometry holds at most 65535",
                        "reduce the vertex count");
    } else if (!ped::SkinStream(mesh, plan.boneOfJoint, plan.inverseBinds, skin, error)) {
        glb.Out().Error(glb.Node(plan.meshNode), "the loader rejects the skin: " + error,
                        "limit the weights to 4 per vertex and export with skinning on");
    }
}

}  // namespace

bool IsPedBone(int32_t boneId) {
    return FindBone(boneId) != nullptr;
}

void CheckPed(const GlbCheck& glb) {
    if (glb.Subject().manifest && (glb.Subject().manifest->BoolOr("slot", false))) {
        return;
    }
    if (SkinnedMeshes(glb) == 0) {
        glb.Out().Error(glb.File(), "a ped needs a skinned mesh",
                        "parent the mesh to the armature with an Armature modifier and export "
                        "with skinning on");
    }
    CheckJoints(glb);
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        const std::string& role = glb.Document().Node(node).role;
        if (!glb.InModel(node)) {
            continue;
        }
        if (!role.empty() && role != "root") {
            glb.Out().Error(glb.Node(node), "role " + role + " does not exist on peds",
                            "remove the role; peds use root and joints only");
        }
        if (glb.Document().Node(node).collision) {
            glb.Out().Warning(glb.Node(node), "peds use the engine's collision; ignored",
                              "delete the collision node");
        }
    }
    CheckPedPipeline(glb);
}

void CheckClothing(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    std::map<std::string, const cgltf_node*> shapes;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        const core::JsonValue* gtasa = glb.NodeGtasa(node);
        const std::string shape = gtasa ? gtasa->StringOr("bodyShape", "") : "";
        const int32_t bone = BoneIdOf(glb, node);
        if (bone >= 0 && !IsPedBone(bone)) {
            glb.Out().Error(glb.Node(node), "boneId " + std::to_string(bone) +
                                                " is not a bone of the ped skeleton");
        }
        if (shape.empty()) {
            continue;
        }
        if (!node->mesh || !node->skin) {
            glb.Out().Error(glb.Node(node), "body shape " + shape + " needs a skinned mesh");
        } else if (!shapes.emplace(shape, node).second) {
            glb.Out().Error(glb.Node(node), "a second body shape " + shape,
                            "mark exactly one mesh each as normal, fat and ripped");
        }
    }
    for (const char* shape : {"normal", "fat", "ripped"}) {
        if (shapes.count(shape) == 0) {
            glb.Out().Error(glb.File(), std::string("no mesh with bodyShape ") + shape,
                            "mark three skinned meshes as normal, fat and ripped");
        }
    }
    if (shapes.count("normal") != 0) {
        for (const char* shape : {"fat", "ripped"}) {
            if (shapes.count(shape) != 0) {
                CompareShapes(glb, shapes["normal"], shapes[shape]);
            }
        }
    }
}

}  // namespace validate
