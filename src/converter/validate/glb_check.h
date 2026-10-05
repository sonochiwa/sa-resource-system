#pragma once

#include "converter/validate/report.h"
#include "converter/validate/schemas.h"
#include "core/json.h"
#include "model/gltf_document.h"
#include "model/rigid_frames.h"
#include "model/transform.h"
#include "vfs/file_index.h"

#include <string>
#include <vector>

// The state every glb check shares: the loaded document, where the glb sits,
// the model tree of format.md 5.3 and labels that name glTF objects the way
// Blender shows them.
namespace validate {

struct CheckContext {
    const Schemas& schemas;
    const vfs::FileIndex& index;
    Report& report;
    bool hasBase = false;
};

struct GlbSubject {
    std::wstring physical;
    // Logical path of the glb file; empty when the layout does not give one.
    std::string logicalPath;
    std::string fileName;
    // The asset type its category folder and data give (format.md 3); empty
    // for a glb outside the category folders.
    std::string type;
    std::string modelName;
};

class GlbCheck {
public:
    GlbCheck(const CheckContext& context, const GlbSubject& subject,
             const model::GltfDocument& document);

    const CheckContext& Context() const { return context_; }
    const GlbSubject& Subject() const { return subject_; }
    const model::GltfDocument& Document() const { return document_; }
    const cgltf_data& Data() const { return document_.data(); }
    Report& Out() const { return context_.report; }

    // "infernus.glb node "door_lf" (#12)" and the like.
    std::string Node(const cgltf_node* node) const;
    std::string Mesh(const cgltf_mesh* mesh) const;
    std::string Material(const cgltf_material* material) const;
    std::string Image(const cgltf_image* image) const;
    std::string File() const { return subject_.fileName; }

    // The extras.gtasa object of an object, or nullptr when it has none.
    const core::JsonValue* NodeGtasa(const cgltf_node* node) const;
    const core::JsonValue* MaterialGtasa(const cgltf_material* material) const;

    // The node with role root; nullptr when there is none or more than one.
    const cgltf_node* Root() const { return root_; }
    // The root node's extras.gtasa, which holds the asset's data, or nullptr.
    const core::JsonValue* AssetData() const { return root_ ? NodeGtasa(root_) : nullptr; }
    // True for the root's subtree plus skinned meshes and their joints.
    bool InModel(const cgltf_node* node) const;
    // The node's transform relative to the root, GTA axes.
    model::Mat4 World(const cgltf_node* node) const;
    // Nearest ancestor (not the node itself) with extras.gtasa.role other
    // than root, or nullptr.
    const cgltf_node* RoleAncestor(const cgltf_node* node) const;

    size_t Index(const cgltf_node* node) const;

private:
    void ParseExtras();
    void FindRoot();

    const CheckContext& context_;
    const GlbSubject& subject_;
    const model::GltfDocument& document_;
    std::vector<core::JsonValue> nodeExtras_;
    std::vector<core::JsonValue> materialExtras_;
    std::vector<bool> inModel_;
    const cgltf_node* root_ = nullptr;
};

// The gtasa object inside a parsed extras document, or nullptr.
const core::JsonValue* GtasaOf(const core::JsonValue& extras);

// A warning per node whose scale or shear a loader plan took from its frame
// (format.md 5.2).
void ReportRigidFrames(const GlbCheck& glb, const std::vector<model::RigidNode>& rigid);

}  // namespace validate
