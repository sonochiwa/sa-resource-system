#include "converter/verify/object_glb.h"

#include "converter/ascii_text.h"
#include "converter/convert/object_scene.h"
#include "converter/convert/texture_library.h"
#include "converter/convert/transform.h"
#include "converter/file_io.h"
#include "converter/verify/glb_parts.h"
#include "converter/verify/loader_effects.h"
#include "converter/verify/object_effect_keys.h"
#include "converter/verify/object_reference.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <cmath>
#include <map>

namespace verify {

namespace {

std::array<float, 3> Origin(const convert::Matrix4& toRoot) {
    const convert::Vec3d point = convert::TransformPoint(toRoot, {});
    return {static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(point.z)};
}

std::array<float, 3> ToFloats(const convert::Vec3d& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

// Bakes a mesh as the loader does: positions by the matrix, normals by its
// inverse transpose made unit length again, faces reversed by a mirror.
void Bake(GeometryState& part, const convert::Matrix4& bake) {
    if (convert::IsIdentity(bake, 0.0)) {
        return;
    }
    const convert::Matrix4 normalMatrix = convert::NormalMatrix(bake);
    for (VertexState& vertex : part.vertices) {
        const auto& p = vertex.position;
        const auto& n = vertex.normal;
        vertex.position = ToFloats(convert::TransformPoint(bake, {p[0], p[1], p[2]}));
        vertex.normal = ToFloats(convert::TransformNormal(normalMatrix, {n[0], n[1], n[2]}));
    }
    if (convert::Determinant3(bake) < 0.0) {
        for (std::array<uint32_t, 3>& triangle : part.triangles) {
            std::swap(triangle[1], triangle[2]);
        }
    }
}

// Appends a mesh's geometry baked into root space.
void Merge(GeometryState& target, bool& empty, GeometryState part, const convert::Matrix4& bake) {
    Bake(part, bake);
    if (empty) {
        target = std::move(part);
        empty = false;
        return;
    }
    const uint32_t base = static_cast<uint32_t>(target.vertices.size());
    const int materialBase = static_cast<int>(target.materials.size());
    target.vertices.insert(target.vertices.end(), part.vertices.begin(), part.vertices.end());
    for (const std::array<uint32_t, 3>& triangle : part.triangles) {
        target.triangles.push_back({triangle[0] + base, triangle[1] + base, triangle[2] + base});
    }
    for (int material : part.triangleMaterials) {
        target.triangleMaterials.push_back(material + materialBase);
    }
    target.materials.insert(target.materials.end(), part.materials.begin(), part.materials.end());
    target.modulate = NeedsModulate(target.materials);
}

class Walker {
public:
    Walker(const convert::ModelDefinition& object, ObjectState& target,
           std::vector<std::string>& messages)
        : definition(object), state(target), problems(messages),
          atomic(object.kind == convert::ObjectKind::Object ||
                 object.kind == convert::ObjectKind::TimedObject),
          animated(object.kind == convert::ObjectKind::AnimatedObject) {}

    // parentFrameWorld: the loader's transform of the nearest frame above,
    // relative to the root.
    void Visit(const cgltf_node* node, const convert::Matrix4& parentToRoot, bool root,
               const std::string& owner, const std::string& parentFrame,
               const convert::Matrix4& parentFrameWorld) {
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(node->extras, storage);
        const convert::Matrix4 local = root ? convert::Matrix4{} : NodeLocalGta(node);
        const convert::Matrix4 toRoot = convert::Multiply(parentToRoot, local);
        if (gtasa != nullptr && ReadDataNode(node, *gtasa, toRoot, owner)) {
            return;
        }
        std::string childOwner = owner;
        std::string frameName = parentFrame;
        convert::Matrix4 frameWorld = parentFrameWorld;
        if (atomic) {
            const bool damaged = gtasa != nullptr && gtasa->StringOr("state", "") == "damaged";
            childOwner = damaged ? "damaged" : owner;
            if (node->mesh != nullptr) {
                AddAtomicMesh(node, damaged ? "damaged" : "atomic", toRoot);
            }
        } else {
            // Animated objects keep position and rotation in their frames and
            // bake the rest into the meshes (format.md 5.2).
            frameWorld = root ? convert::Matrix4{}
                              : (animated ? convert::RebuiltFrame(toRoot) : toRoot);
            const convert::Matrix4 frameLocal =
                root ? convert::Matrix4{}
                     : convert::Multiply(convert::InverseAffine(parentFrameWorld), frameWorld);
            const convert::Matrix4 bake =
                frameWorld.m == toRoot.m
                    ? convert::Matrix4{}
                    : convert::Multiply(convert::InverseAffine(frameWorld), toRoot);
            frameName = AddFrame(node, gtasa, frameLocal, bake, root, parentFrame);
        }
        for (size_t i = 0; i < node->children_count; ++i) {
            Visit(node->children[i], toRoot, false, childOwner, frameName, frameWorld);
        }
    }

    void Finish() {
        for (const auto& [name, geometry] : atomicGeometries) {
            FrameState frame;
            frame.name = name;
            frame.geometry = static_cast<int>(state.model.geometries.size());
            state.model.frames.push_back(frame);
            state.model.geometries.push_back(geometry);
        }
    }

    std::vector<GeometryState> fragments;

private:
    bool ReadDataNode(const cgltf_node* node, const JsonValue& gtasa,
                      const convert::Matrix4& toRoot, const std::string& owner) {
        if (gtasa.Find("collision") != nullptr) {
            state.model.collision.present = true;
            return true;
        }
        if (gtasa.Find("corona") != nullptr || gtasa.Find("effect") != nullptr) {
            if (gtasa.Find("corona") != nullptr && node->light == nullptr) {
                problems.push_back("corona node without a KHR_lights_punctual light");
            }
            formats::Effect2d effect;
            std::string error;
            if (ObjectLoaderEffect(node, Origin(toRoot), effect, error)) {
                state.effects.push_back(EffectKey(effect));
            } else {
                problems.push_back(error);
            }
            return true;
        }
        if (gtasa.StringOr("role", "") == "breakable") {
            ReadBreakable(node, gtasa, toRoot, owner);
            return true;
        }
        return false;
    }

    void ReadBreakable(const cgltf_node* node, const JsonValue& gtasa,
                       const convert::Matrix4& toRoot, const std::string& owner) {
        if (node->mesh == nullptr) {
            problems.push_back("breakable node without a mesh");
            return;
        }
        const JsonValue* breakable = gtasa.Find("breakable");
        const int rule =
            breakable != nullptr ? static_cast<int>(breakable->NumberOr("positionRule", 0)) : 0;
        state.breakables.push_back(owner + " rule " + std::to_string(rule));
        GeometryState geometry = ReadGeometry(node->mesh, nullptr, problems);
        bool empty = true;
        GeometryState baked;
        Merge(baked, empty, geometry, toRoot);
        for (size_t t = 0; t < baked.triangles.size(); ++t) {
            std::array<std::array<float, 3>, 3> positions{};
            std::array<std::array<float, 2>, 3> texCoords{};
            std::array<std::array<uint8_t, 4>, 3> colours{};
            for (size_t c = 0; c < 3; ++c) {
                const VertexState& vertex = baked.vertices[baked.triangles[t][c]];
                positions[c] = vertex.position;
                texCoords[c] = vertex.texCoords[0];
                colours[c] = vertex.prelight;
            }
            const MaterialState& material =
                baked.materials[static_cast<size_t>(baked.triangleMaterials[t])];
            state.breakables.push_back(BreakableTriangleKey(
                owner, positions, texCoords, colours, material.texture,
                {material.colour[0], material.colour[1], material.colour[2]}));
        }
        fragments.push_back(baked);
    }

    void AddAtomicMesh(const cgltf_node* node, const std::string& name,
                       const convert::Matrix4& toRoot) {
        JsonValue meshStorage;
        const JsonValue* meshExtras = ReadGtasaExtras(node->mesh->extras, meshStorage);
        GeometryState part = ReadGeometry(node->mesh, meshExtras, problems);
        ReadMaterialExtras(node->mesh, part, name);
        auto found = atomicGeometries.find(name);
        if (found == atomicGeometries.end()) {
            found = atomicGeometries.emplace(name, GeometryState{}).first;
            emptyGeometries[name] = true;
        }
        Merge(found->second, emptyGeometries[name], part, toRoot);
    }

    std::string FrameName(const cgltf_node* node, const JsonValue* gtasa, bool root) const {
        if (root && definition.kind == convert::ObjectKind::Weapon) {
            return definition.name;
        }
        const std::string role = gtasa != nullptr ? gtasa->StringOr("role", "") : "";
        const std::string side = gtasa != nullptr ? gtasa->StringOr("side", "") : "";
        if (definition.kind == convert::ObjectKind::Weapon && !role.empty()) {
            for (const char* name : {"gunflash", "minigun2", "jetball1", "jetball2"}) {
                std::string candidateRole;
                std::string candidateSide;
                if (convert::WeaponRole(name, candidateRole, candidateSide) &&
                    candidateRole == role && candidateSide == side) {
                    return name;
                }
            }
            problems.push_back("weapon role " + role + " " + side + " has no frame name");
        }
        return StripBlenderSuffix(node->name != nullptr ? node->name : "");
    }

    std::string AddFrame(const cgltf_node* node, const JsonValue* gtasa,
                         const convert::Matrix4& local, const convert::Matrix4& bake, bool root,
                         const std::string& parent) {
        FrameState frame;
        frame.name = FrameName(node, gtasa, root);
        frame.parent = root ? std::string() : parent;
        frame.local = local;
        if (node->mesh != nullptr) {
            JsonValue meshStorage;
            const JsonValue* meshExtras = ReadGtasaExtras(node->mesh->extras, meshStorage);
            GeometryState geometry = ReadGeometry(node->mesh, meshExtras, problems);
            Bake(geometry, bake);
            ReadMaterialExtras(node->mesh, geometry, frame.name);
            frame.geometry = static_cast<int>(state.model.geometries.size());
            state.model.geometries.push_back(std::move(geometry));
        }
        state.model.frames.push_back(frame);
        return frame.name;
    }

    // UV animations and the tag layer flag of each primitive's material.
    void ReadMaterialExtras(const cgltf_mesh* mesh, const GeometryState& geometry,
                            const std::string& owner) {
        std::vector<size_t> slots(geometry.materials.size(), 0);
        for (size_t p = 0; p < mesh->primitives_count && p < geometry.materials.size(); ++p) {
            const cgltf_material* material = mesh->primitives[p].material;
            JsonValue storage;
            const JsonValue* gtasa =
                material != nullptr ? ReadGtasaExtras(material->extras, storage) : nullptr;
            if (gtasa == nullptr) {
                continue;
            }
            const std::string key = MaterialKey(geometry.materials[p]);
            if (gtasa->BoolOr("tagLayer", false)) {
                state.tagLayers.push_back(owner + "/" + key);
            }
            const JsonValue* animations = gtasa->Find("uvAnimations");
            for (size_t a = 0; animations != nullptr && a < animations->items.size(); ++a) {
                const JsonValue& animation = animations->items[a];
                const JsonValue* keys = animation.Find("keys");
                const double last = keys && !keys->items.empty()
                                        ? keys->items.back().NumberOr("time", 0)
                                        : 0;
                const float duration = static_cast<float>(animation.NumberOr("duration", last));
                const int slot =
                    static_cast<int>(animation.NumberOr("slot", static_cast<double>(a)));
                std::string line = owner + "/" + key + ": slot " + std::to_string(slot) + " " +
                                   animation.StringOr("name", "") + " " +
                                   (keys ? ExactNumber(duration) : "placeholder");
                if (keys) {
                    line += " " + std::string(animation.StringOr("interpolation", "parameter"));
                }
                for (size_t k = 0; keys != nullptr && k < keys->items.size(); ++k) {
                    const float time = static_cast<float>(keys->items[k].NumberOr("time", 0));
                    line += " " + ExactNumber(time);
                    const JsonValue* uv = keys->items[k].Find("uv");
                    for (size_t v = 0; uv != nullptr && v < uv->items.size(); ++v) {
                        line += "," + ExactNumber(static_cast<float>(uv->items[v].number));
                    }
                }
                state.uvAnimations.push_back(line);
            }
        }
    }

    const convert::ModelDefinition& definition;
    ObjectState& state;
    std::vector<std::string>& problems;
    bool atomic;
    bool animated;
    std::map<std::string, GeometryState> atomicGeometries;
    std::map<std::string, bool> emptyGeometries;
};

const cgltf_node* FindRoot(const cgltf_data* data, std::string& error) {
    const cgltf_node* root = nullptr;
    for (size_t i = 0; i < data->nodes_count; ++i) {
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(data->nodes[i].extras, storage);
        if (gtasa != nullptr && gtasa->StringOr("role", "") == "root") {
            if (root != nullptr) {
                error = "more than one node has role root";
                return nullptr;
            }
            root = &data->nodes[i];
        }
    }
    if (root == nullptr && error.empty()) {
        error = "no node has role root";
    }
    return root;
}

}

bool BuildObjectGlbState(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                         const convert::ModelDefinition& definition, ObjectState& state,
                         std::vector<std::string>& problems, std::string& error) {
    const cgltf_node* root = FindRoot(glb.Data(), error);
    if (root == nullptr) {
        return false;
    }
    JsonValue storage;
    const JsonValue* gtasa = ReadGtasaExtras(root->extras, storage);
    state.model.collision.present =
        gtasa != nullptr && gtasa->Find("collisionBounds") != nullptr;
    Walker walker(definition, state, problems);
    walker.Visit(root, convert::Matrix4{}, true, "atomic", std::string(), convert::Matrix4{});
    walker.Finish();
    std::string collisionError;
    if (state.model.collision.present &&
        !CompileGlbCollision(glbPath, CollisionPath::kArchive, state.model.collision,
                             collisionError)) {
        problems.push_back("the loader rejects the collision: " + collisionError);
    }
    std::vector<GeometryState> all = state.model.geometries;
    all.insert(all.end(), walker.fragments.begin(), walker.fragments.end());
    ReadTextures(glb, glbPath, all, state.model.textures, problems);
    return true;
}

}
