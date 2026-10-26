#include "converter/validate/extras_checks.h"

#include "model/extras.h"
#include "model/uv_animations.h"
#include "model/uv_animation_stream.h"

#include <cstring>
#include <string>
#include <vector>

namespace validate {
namespace {

constexpr size_t kRoadsignSlots = 4;

// Blender writes its own keys (gltf2_*); the format ignores them anywhere.
bool IsBlenderKey(const std::string& location) {
    const size_t dot = location.find_last_of('.');
    const std::string key = dot == std::string::npos ? location : location.substr(dot + 1);
    return key.compare(0, 6, "gltf2_") == 0;
}

std::string FixFor(const SchemaIssue& issue) {
    const std::string& text = issue.message;
    if (issue.kind == SchemaIssue::Kind::kUnknownKey) {
        return "remove the key or correct its spelling";
    }
    if (text.find("is not an allowed value") != std::string::npos) {
        return "use one of the listed values (the Resource System panel in Blender lists them)";
    }
    if (text.find("missing required key") != std::string::npos) {
        return "add the key";
    }
    if (text.find("must not have") != std::string::npos) {
        return "remove the keys that cannot be combined";
    }
    return {};
}

core::JsonValue Parse(const char* text) {
    core::JsonValue value;
    std::string error;
    if (text) {
        core::ParseJson(text, std::strlen(text), value, error);
    }
    return value;
}

void CheckObject(const GlbCheck& glb, const core::JsonValue* gtasa, const char* pointer,
                 const std::string& subject, bool unknownKeysAreErrors = false) {
    if (!gtasa) {
        return;
    }
    if (!gtasa->IsObject()) {
        glb.Out().Error(subject, "extras.gtasa must be an object",
                        "store the GTA data as a dictionary custom property named gtasa");
        return;
    }
    ReportSchemaIssues(glb.Context().schemas.extras, *gtasa, pointer, "extras.gtasa", subject,
                       unknownKeysAreErrors, glb.Out());
}

// A road sign stores four line slots: the shown lines, then hiddenLines.
void CheckRoadsign(const GlbCheck& glb, const core::JsonValue* gtasa, const std::string& subject) {
    const core::JsonValue* effect = gtasa && gtasa->IsObject() ? gtasa->Find("effect") : nullptr;
    if (!effect || effect->StringOr("type", "") != "roadsign") {
        return;
    }
    const core::JsonValue* lines = effect->Find("lines");
    const core::JsonValue* hidden = effect->Find("hiddenLines");
    const size_t count =
        (lines ? lines->Items().size() : 0) + (hidden ? hidden->Items().size() : 0);
    if (count > kRoadsignSlots) {
        glb.Out().Warning(subject,
                          "the road sign has " + std::to_string(count) +
                              " lines and hidden lines; its four slots keep the first four",
                          "remove hiddenLines past the fourth slot");
    }
}

// A material plays one UV animation per slot, as the UV Animation PLG stores
// one name per slot; the loader keeps the first animation of a slot.
void CheckUvAnimationSlots(const GlbCheck& glb, const core::JsonValue* gtasa,
                           const std::string& subject) {
    const core::JsonValue* animations =
        gtasa && gtasa->IsObject() ? gtasa->Find("uvAnimations") : nullptr;
    std::vector<std::string> taken(model::kUvAnimationSlots);
    std::vector<bool> occupied(model::kUvAnimationSlots, false);
    for (size_t i = 0; animations && i < animations->Items().size(); ++i) {
        const core::JsonValue& animation = animations->Items()[i];
        const std::string name = animation.StringOr("name", "");
        const std::string error = model::UvAnimationError(animation);
        if (!error.empty()) {
            glb.Out().Error(subject, "UV animation #" + std::to_string(i) + ": " + error,
                            "use ordered zero-time opening keys and a later key per node; "
                            "the loader ignores invalid inline animations");
        }
        if (name.size() > 31 || name.find('\0') != std::string::npos) {
            glb.Out().Error(subject, "UV animation #" + std::to_string(i) +
                                        " name does not fit its 31-byte native string",
                            "use at most 31 UTF-8 bytes without embedded NUL characters");
        }
        const double slot = animation.NumberOr("slot", static_cast<double>(i));
        if (slot < 0.0 || slot >= static_cast<double>(model::kUvAnimationSlots)) {
            continue;
        }
        std::string& owner = taken[static_cast<size_t>(slot)];
        const std::string label = name.empty() ? "#" + std::to_string(i) : name;
        if (occupied[static_cast<size_t>(slot)]) {
            glb.Out().Error(subject,
                            "UV animations " + owner + " and " + label + " share slot " +
                                std::to_string(static_cast<int>(slot)) +
                                "; a slot plays one animation and the loader keeps " + owner,
                            "give each UV animation of the material its own slot");
        }
        if (!occupied[static_cast<size_t>(slot)]) {
            owner = label;
            occupied[static_cast<size_t>(slot)] = true;
        }
    }
}

// The specular plugin's stream reader keeps a material's specular data only
// with a factor other than 0 and a texture it finds (format.md 6.4).
void CheckSpecular(const GlbCheck& glb, const cgltf_material& material) {
    const model::SpecularExtras& specular = glb.Document().Material(&material).specularMap;
    if (!specular.present) {
        return;
    }
    if (specular.factor == 0.0f) {
        glb.Out().Info(glb.Material(&material),
                       "specular factor 0: the game keeps no specular data for the material");
    } else if (model::TextureRefName(specular.texture).empty()) {
        glb.Out().Warning(glb.Material(&material),
                          "specular has a factor but no texture; the game keeps no specular "
                          "data for the material",
                          "name the specular texture, e.g. vehiclespecdot64");
    }
}

// materialSlots gives each primitive its own material list position.
void CheckMaterialSlots(const GlbCheck& glb, const cgltf_mesh& mesh) {
    const model::MeshExtras extras = model::ParseMeshExtras(mesh.extras.data);
    if (!extras.materialSlots.empty() &&
        !model::IsSlotPermutation(extras.materialSlots, mesh.primitives_count)) {
        glb.Out().Error(glb.Mesh(&mesh),
                        "materialSlots does not give each of the " +
                            std::to_string(mesh.primitives_count) +
                            " primitives its own position; the loader rejects the mesh",
                        "list each position from 0 once, one per primitive, or remove "
                        "materialSlots");
    }
}

// Extras on these objects never reach the loader: Blender drops them.
void WarnUnread(const GlbCheck& glb, const char* extras, const std::string& subject) {
    const core::JsonValue value = Parse(extras);
    if (GtasaOf(value)) {
        glb.Out().Warning(subject, "extras.gtasa here is never read (Blender drops these extras)",
                          "put texture hints in the material's extras.gtasa.textureHints");
    }
}

}  // namespace

void ReportSchemaIssues(const JsonSchema& schema, const core::JsonValue& value,
                        const std::string& pointer, const std::string& prefix,
                        const std::string& subject, bool unknownKeysAreErrors, Report& report) {
    std::vector<SchemaIssue> issues;
    schema.Validate(value, pointer, issues);
    for (const SchemaIssue& issue : issues) {
        if (IsBlenderKey(issue.location)) {
            continue;
        }
        const std::string where =
            issue.location.empty() ? prefix : (prefix.empty() ? "" : prefix + ".") + issue.location;
        const std::string message = (where.empty() ? "" : where + ": ") + issue.message;
        const bool warning = issue.kind == SchemaIssue::Kind::kUnknownKey && !unknownKeysAreErrors;
        if (warning) {
            report.Warning(subject, message + " (ignored)", FixFor(issue));
        } else {
            report.Error(subject, message, FixFor(issue));
        }
    }
}

void CheckExtras(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    // The root also holds the asset's data, whose keys its type decides
    // (format.md 4); without a type only its node keys are checked. A
    // misspelt key of the data changes what the game loads (an object
    // without drawDistance is a clump), so unknown keys there are errors.
    const std::string& type = glb.Subject().type;
    const std::string root = type.empty() ? "#/$defs/nodeKeys" : "#/$defs/" + type;
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        const bool isRoot = node == glb.Root();
        CheckObject(glb, glb.NodeGtasa(node), isRoot ? root.c_str() : "#/$defs/node",
                    glb.Node(node), isRoot && !type.empty());
        CheckRoadsign(glb, glb.NodeGtasa(node), glb.Node(node));
    }
    for (cgltf_size i = 0; i < data.meshes_count; ++i) {
        const core::JsonValue extras = Parse(data.meshes[i].extras.data);
        CheckObject(glb, GtasaOf(extras), "#/$defs/mesh", glb.Mesh(&data.meshes[i]));
        CheckMaterialSlots(glb, data.meshes[i]);
    }
    for (cgltf_size i = 0; i < data.materials_count; ++i) {
        CheckObject(glb, glb.MaterialGtasa(&data.materials[i]), "#/$defs/material",
                    glb.Material(&data.materials[i]));
        CheckUvAnimationSlots(glb, glb.MaterialGtasa(&data.materials[i]),
                              glb.Material(&data.materials[i]));
        CheckSpecular(glb, data.materials[i]);
    }
    for (cgltf_size i = 0; i < data.scenes_count; ++i) {
        const core::JsonValue extras = Parse(data.scenes[i].extras.data);
        CheckObject(glb, GtasaOf(extras), "#/$defs/scene", glb.File() + " scene");
    }
    for (cgltf_size i = 0; i < data.animations_count; ++i) {
        const cgltf_animation& animation = data.animations[i];
        const std::string label = animation.name ? animation.name : "#" + std::to_string(i);
        const std::string name = glb.File() + " animation " + label;
        const core::JsonValue extras = Parse(animation.extras.data);
        CheckObject(glb, GtasaOf(extras), "#/$defs/animation", name);
        for (cgltf_size j = 0; j < animation.samplers_count; ++j) {
            const core::JsonValue samplerExtras = Parse(animation.samplers[j].extras.data);
            CheckObject(glb, GtasaOf(samplerExtras), "#/$defs/animationSampler",
                        name + " sampler #" + std::to_string(j));
        }
    }
    WarnUnread(glb, data.asset.extras.data, glb.File() + " asset");
    for (cgltf_size i = 0; i < data.images_count; ++i) {
        WarnUnread(glb, data.images[i].extras.data, glb.Image(&data.images[i]));
    }
    for (cgltf_size i = 0; i < data.textures_count; ++i) {
        WarnUnread(glb, data.textures[i].extras.data,
                   glb.File() + " texture #" + std::to_string(i));
    }
    for (cgltf_size i = 0; i < data.samplers_count; ++i) {
        WarnUnread(glb, data.samplers[i].extras.data,
                   glb.File() + " sampler #" + std::to_string(i));
    }
}

}  // namespace validate
