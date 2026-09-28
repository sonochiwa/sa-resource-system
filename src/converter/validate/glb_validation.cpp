#include "converter/validate/glb_validation.h"

#include "converter/validate/collision_checks.h"
#include "converter/validate/extras_checks.h"
#include "converter/validate/mesh_checks.h"
#include "converter/validate/model_checks.h"
#include "converter/validate/texture_checks.h"
#include "converter/validate/vehicle_checks.h"
#include "core/file.h"
#include "model/extras.h"

#include <cstring>

namespace validate {
namespace {

constexpr uint32_t kGlbMagic = 0x46546C67;
constexpr uint32_t kGlbVersion = 2;
constexpr size_t kGlbHeaderSize = 12;
constexpr size_t kMaxFrameName = 23;

// Extensions the loader accepts (format.md 3.1); others in extensionsUsed
// are ignored.
constexpr const char* kSupportedExtensions[] = {
    "KHR_lights_punctual", "KHR_materials_variants", "KHR_texture_transform",
    "KHR_mesh_quantization", "MSFT_texture_dds", "KHR_texture_basisu",
};

uint32_t ReadU32(const std::vector<uint8_t>& bytes, size_t offset) {
    uint32_t value = 0;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

bool CheckContainer(const CheckContext& context, const GlbSubject& subject) {
    std::vector<uint8_t> bytes;
    if (!core::ReadWholeFile(subject.physical, bytes)) {
        context.report.Error(subject.fileName, "cannot read the file");
        return false;
    }
    if (bytes.size() < kGlbHeaderSize || ReadU32(bytes, 0) != kGlbMagic) {
        context.report.Error(subject.fileName, "not a binary glTF file",
                             "export as glTF Binary (.glb)");
        return false;
    }
    if (ReadU32(bytes, 4) != kGlbVersion) {
        context.report.Error(subject.fileName,
                             "glTF version " + std::to_string(ReadU32(bytes, 4)) +
                                 "; only glTF 2.0 is supported",
                             "export with a glTF 2.0 exporter");
        return false;
    }
    return true;
}

void CheckExtensions(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.extensions_used_count; ++i) {
        const char* name = data.extensions_used[i];
        bool supported = false;
        for (const char* known : kSupportedExtensions) {
            supported = supported || std::strcmp(name, known) == 0;
        }
        if (!supported) {
            glb.Out().Warning(glb.File(), std::string("extension ") + name +
                                              " is not supported and is ignored");
        }
    }
}

void CheckRoot(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    std::vector<const cgltf_node*> roots;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        if (glb.Document().Node(&data.nodes[i]).role == "root") {
            roots.push_back(&data.nodes[i]);
        }
    }
    if (roots.empty()) {
        glb.Out().Error(glb.File(), "no node has role root",
                        "select the model's top node and set Role to root in the Resource "
                        "System panel (it also sets formatVersion 1)");
    }
    for (size_t i = 1; i < roots.size(); ++i) {
        glb.Out().Error(glb.Node(roots[i]), "a second node with role root (the first is " +
                                                glb.Node(roots[0]) + ")",
                        "keep role root on one node only");
    }
}

bool IsAncestorOfRoot(const GlbCheck& glb, const cgltf_node* node) {
    for (const cgltf_node* n = glb.Root(); n; n = n->parent) {
        if (n == node) {
            return true;
        }
    }
    return false;
}

void CheckOutsideNodes(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        if (glb.InModel(node)) {
            continue;
        }
        if (IsAncestorOfRoot(glb, node)) {
            glb.Out().Info(glb.Node(node), "wrapper node above the root; dropped");
        } else if (node->mesh || glb.NodeGtasa(node) || node->light) {
            glb.Out().Warning(glb.Node(node), "outside the model (not below the root node); "
                                              "ignored",
                              "parent it under the node with role root");
        }
    }
}

bool IsAscii(const std::string& text) {
    for (unsigned char c : text) {
        if (c < 0x20 || c > 0x7E) {
            return false;
        }
    }
    return true;
}

// Vehicles get their frame names from the loader's own rules (vehicle_checks).
void CheckFrameNames(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        const model::NodeExtras& extras = glb.Document().Node(node);
        // A mesh node without extras of a clump loaded by name is an atomic,
        // not a frame (format.md 6.4).
        const bool atomicOnly = !extras.present && glb.Subject().type == "clump" &&
                                glb.Subject().manifest &&
                                glb.Subject().manifest->BoolOr("loadedByName", false);
        if (!glb.InModel(node) || (!extras.present && !node->mesh) || extras.collision ||
            extras.effect || extras.corona || atomicOnly) {
            continue;
        }
        const std::string name = model::StripBlenderSuffix(node->name ? node->name : "");
        if (!IsAscii(name)) {
            glb.Out().Warning(glb.Node(node), "the name has characters outside printable ASCII",
                              "rename the node with letters, digits and _ only");
        } else if (extras.role.empty() && name.size() > kMaxFrameName &&
                   glb.Subject().type != "vehicle") {
            glb.Out().Warning(glb.Node(node),
                              "frame name is " + std::to_string(name.size()) +
                                  " characters; the engine keeps 23",
                              "shorten the node name to 23 characters");
        }
    }
}

}  // namespace

void CheckGlbFile(const CheckContext& context, const GlbSubject& subject) {
    if (!CheckContainer(context, subject)) {
        return;
    }
    model::GltfDocument document;
    std::string error;
    if (!document.Load(subject.physical, error)) {
        context.report.Error(subject.fileName, "the loader cannot read the glb: " + error,
                             "re-export it with the Resource System export preset");
        return;
    }
    const GlbCheck glb(context, subject, document);
    CheckExtensions(glb);
    CheckExtras(glb);
    CheckRoot(glb);
    if (glb.Root()) {
        CheckOutsideNodes(glb);
    }
    CheckFrameNames(glb);
    CheckMeshes(glb);
    CheckTextures(glb);
    CheckCollision(glb);
    CheckEffects(glb);
    if (subject.type == "vehicle") {
        CheckVehicle(glb);
    } else if (!subject.type.empty()) {
        CheckModelRules(glb);
    }
}

}  // namespace validate
