#include "converter/validate/model_checks.h"

#include "clothes/clothes_plan.h"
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

// The loader's clothing steps (clothes_loader.cpp): joints, the three body
// shapes read through _VERTEX_ID and compared, the Skin PLG data of each.
void CheckClothingPipeline(const GlbCheck& glb) {
    clothes::ClothesPlan plan;
    std::vector<std::string> warnings;
    std::string error;
    if (!clothes::PlanClothes(glb.Document(), plan, warnings, error)) {
        if (!glb.Out().AssetHasErrors()) {
            glb.Out().Error(glb.File(), "the loader rejects the item: " + error,
                            "keep one skin for the three body shapes, the same vertices (or "
                            "_VERTEX_ID) and triangles in each; edit positions only");
        }
        return;
    }
    for (const std::string& warning : warnings) {
        glb.Out().Warning(glb.File(), "the loader repairs the item: " + warning);
    }
    ReportRigidFrames(glb, plan.skeleton.rigid);
    std::vector<uint8_t> nodes(plan.skeleton.nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i) {
        nodes[i] = static_cast<uint8_t>(i);
    }
    for (size_t shape = 0; shape < clothes::kShapeCount; ++shape) {
        std::vector<uint8_t> skin;
        if (!ped::SkinStream(plan.meshes[shape], nodes, plan.skeleton.inverseBinds,
                             std::vector<ped::MatrixWords>(), skin, error)) {
            glb.Out().Error(glb.File(), std::string(clothes::kShapeNames[shape]) +
                                            ": the loader rejects the skin: " + error,
                            "limit the weights to 4 per vertex and export with skinning on");
        }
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
    ReportRigidFrames(glb, plan.rigid);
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
    } else if (!ped::SkinStream(mesh, plan.boneOfJoint, plan.inverseBinds, plan.inverseBindWords,
                                skin, error)) {
        glb.Out().Error(glb.Node(plan.meshNode), "the loader rejects the skin: " + error,
                        "limit the weights to 4 per vertex and export with skinning on");
    }
}

}  // namespace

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
    if (glb.Out().AssetHasErrors()) {
        return;
    }
    CheckClothingPipeline(glb);
}

}  // namespace validate
