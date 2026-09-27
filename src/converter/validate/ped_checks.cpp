#include "converter/validate/model_checks.h"

#include "converter/validate/schema_text.h"

#include <map>
#include <string>
#include <vector>

namespace validate {
namespace {

struct PedBone {
    int32_t id;
    // Bone ID of the parent joint; -1 for the first bone, under the clump root.
    int32_t parent;
    const char* name;
};

// The stock ped skeleton in male01's HAnim order (format.md 6.1).
constexpr PedBone kPedBones[] = {
    {0, -1, "Root"},          {1, 0, "Pelvis"},        {2, 1, "Spine"},
    {3, 2, "Spine1"},         {4, 3, "Neck"},          {5, 4, "Head"},
    {8, 5, "Jaw"},            {6, 5, "L Brow"},        {7, 5, "R Brow"},
    {31, 4, "L Clavicle"},    {32, 31, "L UpperArm"},  {33, 32, "L ForeArm"},
    {34, 33, "L Hand"},       {35, 34, "L Finger"},    {36, 35, "L Finger01"},
    {21, 4, "R Clavicle"},    {22, 21, "R UpperArm"},  {23, 22, "R ForeArm"},
    {24, 23, "R Hand"},       {25, 24, "R Finger"},    {26, 25, "R Finger01"},
    {302, 3, "L breast"},     {301, 3, "R breast"},    {201, 2, "Belly"},
    {41, 1, "L Thigh"},       {42, 41, "L Calf"},      {43, 42, "L Foot"},
    {44, 43, "L Toe0"},       {51, 1, "R Thigh"},      {52, 51, "R Calf"},
    {53, 52, "R Foot"},       {54, 53, "R Toe0"},
};

const PedBone* FindBone(int32_t id) {
    for (const PedBone& bone : kPedBones) {
        if (bone.id == id) {
            return &bone;
        }
    }
    return nullptr;
}

// The boneId of a node, or -1.
int32_t BoneIdOf(const GlbCheck& glb, const cgltf_node* node) {
    const core::JsonValue* gtasa = glb.NodeGtasa(node);
    const core::JsonValue* id = gtasa ? gtasa->Find("boneId") : nullptr;
    return id && id->IsNumber() ? static_cast<int32_t>(id->AsNumber(-1.0)) : -1;
}

int32_t ParentBoneId(const GlbCheck& glb, const cgltf_node* node) {
    for (const cgltf_node* n = node->parent; n; n = n->parent) {
        const int32_t id = BoneIdOf(glb, n);
        if (id >= 0) {
            return id;
        }
    }
    return -1;
}

void CheckJoints(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    std::map<int32_t, const cgltf_node*> joints;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        const int32_t id = BoneIdOf(glb, node);
        if (id < 0 || !glb.InModel(node)) {
            continue;
        }
        const PedBone* bone = FindBone(id);
        if (!bone) {
            glb.Out().Error(glb.Node(node), "boneId " + std::to_string(id) +
                                                " is not a bone of the ped skeleton",
                            "use the 32 bone IDs of the stock skeleton (format.md 6.1)");
            continue;
        }
        const auto [found, inserted] = joints.emplace(id, node);
        if (!inserted) {
            glb.Out().Error(glb.Node(node), "boneId " + std::to_string(id) + " (" + bone->name +
                                                ") is also on " + glb.Node(found->second),
                            "give every joint its own bone ID");
            continue;
        }
        const int32_t parent = ParentBoneId(glb, node);
        if (parent != bone->parent) {
            glb.Out().Warning(glb.Node(node),
                              std::string(bone->name) + " hangs below bone " +
                                  std::to_string(parent) + " instead of " +
                                  std::to_string(bone->parent) +
                                  "; IK and ragdoll limits assume the stock shape",
                              "parent the joint like the stock skeleton");
        }
    }
    std::vector<std::string> missing;
    for (const PedBone& bone : kPedBones) {
        if (joints.count(bone.id) == 0) {
            missing.push_back(std::to_string(bone.id) + " " + bone.name);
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
