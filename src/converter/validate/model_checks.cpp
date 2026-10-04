#include "converter/validate/model_checks.h"

#include "anim/anp3_writer.h"
#include "anim/anpk_writer.h"
#include "anim/library.h"
#include "converter/validate/collision_checks.h"
#include "converter/validate/cutscene_checks.h"
#include "converter/validate/schema_text.h"
#include "core/file.h"
#include "model/extras.h"
#include "object/object_tree.h"
#include "vfs/logical_path.h"

#include <initializer_list>
#include <map>
#include <set>

namespace validate {
namespace {

constexpr size_t kMaxVertices = 65535;
constexpr size_t kMaxClipName = 23;

bool HasFlag(const GlbCheck& glb, const char* flag) {
    const core::JsonValue* manifest = glb.Subject().manifest;
    const core::JsonValue* flags = manifest ? manifest->Find("flags") : nullptr;
    for (const core::JsonValue& item : flags ? flags->Items() : std::vector<core::JsonValue>()) {
        if (item.AsString("") == flag) {
            return true;
        }
    }
    return false;
}

// Roles a type allows besides root.
void CheckRoles(const GlbCheck& glb, std::initializer_list<const char*> allowed) {
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        const std::string& role = glb.Document().Node(node).role;
        if (role.empty() || role == "root" || !glb.InModel(node)) {
            continue;
        }
        bool known = false;
        std::vector<std::string> names;
        for (const char* name : allowed) {
            known = known || role == name;
            names.push_back(name);
        }
        if (!known) {
            glb.Out().Error(glb.Node(node), "role " + role + " does not exist on " +
                                                glb.Subject().type + " assets",
                            names.empty() ? "remove the role"
                                          : "use " + Join(names, ", ") + " or no role");
        }
    }
}

bool NamedClump(const GlbCheck& glb) {
    const core::JsonValue* manifest = glb.Subject().manifest;
    return glb.Subject().type == "clump" && manifest &&
           manifest->BoolOr("loadedByName", false);
}

// Vehicle material keys do nothing on other models, except named clumps
// (cutscene cars take the vehicle conventions) and the paint and plate
// surfaces of vehicle upgrades.
void CheckVehicleMaterials(const GlbCheck& glb) {
    const std::string& type = glb.Subject().type;
    if (type == "vehicle" || type == "clump" || type == "upgrade") {
        return;
    }
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.materials_count; ++i) {
        const model::MaterialExtras& extras = glb.Document().Material(&data.materials[i]);
        if (!extras.paint.empty() || !extras.light.empty() || extras.plate || extras.remap) {
            glb.Out().Warning(
                glb.Material(&data.materials[i]),
                "paint, light, plate and remap work on vehicles and clumps only; ignored");
        }
    }
}

size_t MeshVertices(const cgltf_mesh* mesh) {
    std::set<const cgltf_accessor*> positions;
    size_t count = 0;
    for (cgltf_size p = 0; p < mesh->primitives_count; ++p) {
        for (cgltf_size a = 0; a < mesh->primitives[p].attributes_count; ++a) {
            const cgltf_attribute& attribute = mesh->primitives[p].attributes[a];
            if (attribute.type == cgltf_attribute_type_position &&
                positions.insert(attribute.data).second) {
                count += attribute.data->count;
            }
        }
    }
    return count;
}

// Objects merge all render meshes into one atomic and the damaged meshes
// into another (format.md 9.2); the loader's own walk decides which mesh
// goes where.
void CheckObject(const GlbCheck& glb, bool worldObject) {
    CheckRoles(glb, {"breakable"});
    const cgltf_data& data = glb.Data();
    object::ObjectTree tree;
    std::string error;
    if (!object::BuildObjectTree(glb.Document(), object::ModelKind::kAtomic,
                                 glb.Subject().modelName, tree, error)) {
        return;
    }
    size_t normal = 0;
    size_t damaged = 0;
    size_t normalMeshes = 0;
    for (const object::MeshNode& mesh : tree.meshes) {
        (mesh.owner == 1 ? damaged : normal) += MeshVertices(mesh.node->mesh);
        normalMeshes += mesh.owner == 1 ? 0 : 1;
    }
    if (normalMeshes == 0) {
        glb.Out().Error(glb.File(), "no mesh without state damaged; the loader rejects the model",
                        "add the intact mesh, or set state ok on it below a damaged node");
    }
    const bool damageable = HasFlag(glb, "damageable");
    if (damageable && damaged == 0) {
        glb.Out().Warning(glb.File(),
                          "flag damageable without a mesh with state damaged: the model has no "
                          "damaged version, so the game draws nothing once it is damaged",
                          "add the damaged mesh (state damaged) or remove the flag");
    }
    if (!damageable && damaged > 0) {
        glb.Out().Warning(glb.File(), "damaged meshes without the damageable flag are ignored",
                          "add damageable to asset.json flags");
    }
    for (size_t count : {normal, damaged}) {
        if (count > kMaxVertices) {
            glb.Out().Error(glb.File(), "the meshes merge into " + std::to_string(count) +
                                            " vertices; a geometry holds at most 65535",
                            "reduce the vertex count or split the model");
        }
    }
    bool tagLayer = false;
    for (cgltf_size i = 0; i < data.materials_count; ++i) {
        const core::JsonValue* gtasa = glb.MaterialGtasa(&data.materials[i]);
        tagLayer = tagLayer || (gtasa && gtasa->BoolOr("tagLayer", false));
    }
    if (HasFlag(glb, "tag") && !tagLayer) {
        glb.Out().Warning(glb.File(), "flag tag without a material with tagLayer",
                          "set tagLayer on the graffiti layer material");
    }
    if (worldObject && CountCollisionNodes(glb) == 0) {
        glb.Out().Warning(glb.File(), "no collision; the object gets an empty collision model",
                          "add collision spheres, boxes or a collision mesh");
    }
}

// The loader's steps (anim/load_hook.cpp): the library read back with the
// converter's rules undone, then written as the package the game's IFP
// loader reads (ANPK for a cutscene or a library with floatKeys, else ANP3).
void CheckLibraryPackage(const GlbCheck& glb) {
    std::vector<uint8_t> bytes;
    if (glb.Out().AssetHasErrors() || !core::ReadWholeFile(glb.Subject().physical, bytes)) {
        return;
    }
    anim::Library library;
    std::vector<uint8_t> package;
    std::string error;
    if (!anim::ReadLibrary(bytes.data(), bytes.size(), library, error) ||
        !anim::WriteAnp3(library, package, error) || !anim::WriteAnpk(library, package, error)) {
        glb.Out().Error(glb.File(), "the loader rejects the library: " + error,
                        "see docs/format.md section 12");
        return;
    }
    if (library.ignoredChannels > 0) {
        glb.Out().Info(glb.File(), std::to_string(library.ignoredChannels) +
                                       " scale channels that hold 1 or shape-key channels are "
                                       "ignored");
    }
    const core::JsonValue* manifest = glb.Subject().manifest;
    const bool cutscene = manifest && manifest->BoolOr("cutscene", false);
    if (cutscene || library.floatKeys) {
        // The game's ANPK loader compresses every clip unless its caller lists
        // the clip, and only the cutscene manager passes a list (format.md
        // 12.4).
        for (const anim::Clip& clip : library.clips) {
            if (!clip.uncompressed) {
                continue;
            }
            glb.Out().Warning(
                glb.File() + " animation \"" + clip.name + "\"",
                cutscene ? "compressed false has no effect in a cutscene library; the cutscene's "
                           "uncompress section decides which clips stay in floats"
                         : "compressed false has no effect with floatKeys; the game compresses "
                           "every clip of the package",
                cutscene ? "list the clip in the uncompress section of the .cut file"
                         : "remove floatKeys from the root to keep the clip in floats");
        }
        return;
    }
    for (const std::string& clip : anim::ClipsBeyondCompressedRange(library)) {
        glb.Out().Warning(glb.File() + " animation \"" + clip + "\"",
                          "a time over 546 s, a translation over 32 m, a rotation component "
                          "over 8 or a value that is not finite does not fit the compressed "
                          "keys; the game keeps the clip in floats",
                          "set extras.gtasa.compressed to false on the animation");
    }
}

void CheckAnimationLibrary(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    std::map<std::string, size_t> names;
    for (cgltf_size i = 0; i < data.animations_count; ++i) {
        const cgltf_animation& clip = data.animations[i];
        const std::string name = clip.name ? clip.name : "";
        const std::string subject = glb.File() + " animation \"" + name + "\"";
        if (name.empty() || name.size() > kMaxClipName) {
            glb.Out().Error(subject, "clip names need 1 to 23 characters",
                            "rename the action");
        } else if (!names.emplace(vfs::PathKey(name), i).second) {
            glb.Out().Error(subject, "a second clip with this name (names compare ignoring case)",
                            "rename one of the actions");
        }
        for (cgltf_size c = 0; c < clip.channels_count; ++c) {
            const cgltf_animation_channel& channel = clip.channels[c];
            if (channel.target_path == cgltf_animation_path_type_weights) {
                glb.Out().Warning(subject, "shape-key channels are ignored");
            }
            if (channel.sampler &&
                channel.sampler->interpolation == cgltf_interpolation_type_cubic_spline) {
                glb.Out().Warning(subject, "CUBICSPLINE keys are resampled at 60 per second",
                                  "use Linear or Constant interpolation");
            }
        }
    }
    if (data.meshes_count > 0) {
        glb.Out().Info(glb.File(), "meshes in an animation library are ignored");
    }
    CheckLibraryPackage(glb);
}

// Animated objects, IDE hier clumps and weapons: the loader's own walk lays
// out the frames (format.md 5.3, 5.4); a skinned clump is laid out as a
// clump loaded by name is. The frames of animated objects keep position and
// rotation only (object_loader.cpp, format.md 5.2); breakable nodes, which no
// clump breaks, are reported.
void CheckClumpObject(const GlbCheck& glb) {
    const bool weapon = glb.Subject().type == "weapon";
    if (!weapon && glb.Data().skins_count > 0) {
        CheckNamedClump(glb);
        return;
    }
    object::ObjectTree tree;
    std::string error;
    if (!object::BuildObjectTree(glb.Document(),
                                 weapon ? object::ModelKind::kWeapon : object::ModelKind::kClump,
                                 glb.Subject().modelName, tree, error)) {
        glb.Out().Error(glb.File(), "the loader rejects the model: " + error,
                        "keep one root and frame names of at most 23 characters");
        return;
    }
    // A weapon's role check already reports them.
    std::vector<const cgltf_node*> breakables;
    for (size_t i = 0; !weapon && i < tree.breakables.size(); ++i) {
        breakables.push_back(tree.breakables[i].node);
    }
    WarnIgnoredBreakables(glb, breakables);
    if (glb.Subject().type == "animatedObject") {
        std::vector<model::FrameSpec> frames;
        std::vector<model::RigidNode> rigid;
        object::PlanClumpFrames(glb.Document(), tree, true, frames, rigid);
        ReportRigidFrames(glb, rigid);
    }
}

}  // namespace

void CheckModelRules(const GlbCheck& glb) {
    const std::string& type = glb.Subject().type;
    CheckVehicleMaterials(glb);
    if (type == "object" || type == "timedObject" || type == "animatedObject") {
        CheckWorldObjectCollision(glb);
    }
    if (type == "object" || type == "timedObject" || type == "upgrade") {
        // Upgrade parts use the vehicle's collision.
        CheckObject(glb, type != "upgrade");
    } else if (type == "weapon") {
        CheckRoles(glb, {"muzzleFlash", "spinningBarrel", "jetpackNozzle"});
        CheckClumpObject(glb);
    } else if (type == "ped") {
        CheckPed(glb);
    } else if (type == "clothing") {
        CheckClothing(glb);
    } else if (type == "animationLibrary") {
        CheckAnimationLibrary(glb);
    } else if (NamedClump(glb)) {
        CheckNamedClump(glb);
    } else if (type == "animatedObject" || type == "clump") {
        CheckClumpObject(glb);
    }
}

}  // namespace validate
