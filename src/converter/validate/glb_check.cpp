#include "converter/validate/glb_check.h"

#include <cstring>

namespace validate {
namespace {

core::JsonValue ParseExtrasText(const char* text) {
    core::JsonValue value;
    std::string error;
    if (text) {
        core::ParseJson(text, std::strlen(text), value, error);
    }
    return value;
}

std::string Quoted(const char* name) {
    return "\"" + std::string(name ? name : "") + "\"";
}

}  // namespace

const core::JsonValue* GtasaOf(const core::JsonValue& extras) {
    return extras.IsObject() ? extras.Find("gtasa") : nullptr;
}

GlbCheck::GlbCheck(const CheckContext& context, const GlbSubject& subject,
                   const model::GltfDocument& document)
    : context_(context), subject_(subject), document_(document) {
    ParseExtras();
    FindRoot();
}

void GlbCheck::ParseExtras() {
    const cgltf_data& data = Data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        nodeExtras_.push_back(ParseExtrasText(data.nodes[i].extras.data));
    }
    for (cgltf_size i = 0; i < data.materials_count; ++i) {
        materialExtras_.push_back(ParseExtrasText(data.materials[i].extras.data));
    }
}

void GlbCheck::FindRoot() {
    const cgltf_data& data = Data();
    inModel_.assign(data.nodes_count, false);
    size_t roots = 0;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        if (document_.Node(&data.nodes[i]).role == "root") {
            root_ = &data.nodes[i];
            ++roots;
        }
    }
    if (roots != 1) {
        root_ = nullptr;
        return;
    }
    toRoot_ = model::InverseAffine(document_.World(root_));
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node& node = data.nodes[i];
        for (const cgltf_node* n = &node; n && !inModel_[i]; n = n->parent) {
            inModel_[i] = n == root_;
        }
        if (node.skin && node.mesh) {
            inModel_[i] = true;
            for (cgltf_size j = 0; j < node.skin->joints_count; ++j) {
                inModel_[Index(node.skin->joints[j])] = true;
            }
        }
    }
}

std::string GlbCheck::Node(const cgltf_node* node) const {
    return subject_.fileName + " node " + Quoted(node->name) + " (#" +
           std::to_string(Index(node)) + ")";
}

std::string GlbCheck::Mesh(const cgltf_mesh* mesh) const {
    return subject_.fileName + " mesh " + Quoted(mesh->name);
}

std::string GlbCheck::Material(const cgltf_material* material) const {
    return subject_.fileName + " material " + Quoted(material->name);
}

std::string GlbCheck::Image(const cgltf_image* image) const {
    return subject_.fileName + " image " +
           Quoted(image->name ? image->name : (image->uri ? image->uri : ""));
}

const core::JsonValue* GlbCheck::NodeGtasa(const cgltf_node* node) const {
    return GtasaOf(nodeExtras_[Index(node)]);
}

const core::JsonValue* GlbCheck::MaterialGtasa(const cgltf_material* material) const {
    return GtasaOf(materialExtras_[cgltf_material_index(&Data(), material)]);
}

bool GlbCheck::InModel(const cgltf_node* node) const {
    return inModel_[Index(node)];
}

model::Mat4 GlbCheck::World(const cgltf_node* node) const {
    return model::GltfToGta(model::Multiply(toRoot_, document_.World(node)));
}

const cgltf_node* GlbCheck::RoleAncestor(const cgltf_node* node) const {
    for (const cgltf_node* n = node->parent; n; n = n->parent) {
        const std::string& role = document_.Node(n).role;
        if (!role.empty()) {
            return role == "root" ? nullptr : n;
        }
    }
    return nullptr;
}

size_t GlbCheck::Index(const cgltf_node* node) const {
    return cgltf_node_index(&Data(), node);
}

void ReportRigidFrames(const GlbCheck& glb, const std::vector<model::RigidNode>& rigid) {
    for (const model::RigidNode& entry : rigid) {
        const bool dropped = entry.reason == model::RigidReason::kJoint ||
                             entry.reason == model::RigidReason::kUpgradeMount;
        glb.Out().Warning(glb.Node(entry.node), model::RigidReasonText(entry.reason),
                          dropped ? "apply the scale (Object > Apply > Scale); the game uses the "
                                    "node unscaled"
                                  : "apply the scale (Object > Apply > Scale); the game shows "
                                    "the meshes scaled either way");
    }
}

}  // namespace validate
