#include "converter/validate/extras_checks.h"

#include <cstring>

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
                 const std::string& subject) {
    if (!gtasa) {
        return;
    }
    if (!gtasa->IsObject()) {
        glb.Out().Error(subject, "extras.gtasa must be an object",
                        "store the GTA data as a dictionary custom property named gtasa");
        return;
    }
    ReportSchemaIssues(glb.Context().schemas.extras, *gtasa, pointer, "extras.gtasa", subject,
                       false, glb.Out());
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
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        CheckObject(glb, glb.NodeGtasa(&data.nodes[i]), "#/$defs/node", glb.Node(&data.nodes[i]));
        CheckRoadsign(glb, glb.NodeGtasa(&data.nodes[i]), glb.Node(&data.nodes[i]));
    }
    for (cgltf_size i = 0; i < data.meshes_count; ++i) {
        const core::JsonValue extras = Parse(data.meshes[i].extras.data);
        CheckObject(glb, GtasaOf(extras), "#/$defs/mesh", glb.Mesh(&data.meshes[i]));
    }
    for (cgltf_size i = 0; i < data.materials_count; ++i) {
        CheckObject(glb, glb.MaterialGtasa(&data.materials[i]), "#/$defs/material",
                    glb.Material(&data.materials[i]));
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
