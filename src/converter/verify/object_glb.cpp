#include "converter/verify/object_glb.h"

#include "converter/ascii_text.h"
#include "converter/convert/object_scene.h"
#include "converter/convert/texture_library.h"
#include "converter/convert/transform.h"
#include "converter/file_io.h"
#include "converter/verify/glb_parts.h"
#include "converter/verify/object_effect_keys.h"
#include "converter/verify/object_reference.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <cmath>
#include <map>

namespace verify {

namespace {

// cgltf keeps mesh extras only as offsets into the JSON chunk (it parses
// them for targetNames), so they are read from there.
const JsonValue* ReadMeshExtras(const cgltf_data* data, const cgltf_mesh* mesh,
                                JsonValue& storage) {
    const cgltf_extras& extras = mesh->extras;
    if (extras.data != nullptr) {
        return ReadGtasaExtras(extras, storage);
    }
    if (data->json == nullptr || extras.end_offset <= extras.start_offset) {
        return nullptr;
    }
    std::string text(data->json + extras.start_offset, extras.end_offset - extras.start_offset);
    std::string error;
    if (!ParseJson(text, storage, error) || !storage.IsObject()) {
        return nullptr;
    }
    const JsonValue* gtasa = storage.Find("gtasa");
    return gtasa != nullptr && gtasa->IsObject() ? gtasa : nullptr;
}

std::array<float, 3> Origin(const convert::Matrix4& toRoot) {
    const convert::Vec3d point = convert::TransformPoint(toRoot, {});
    return {static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(point.z)};
}

std::array<float, 3> Transform(const convert::Matrix4& matrix, const std::array<float, 3>& point,
                               bool direction) {
    if (convert::IsIdentity(matrix, 0.0)) {
        return point;
    }
    convert::Matrix4 linear = matrix;
    if (direction) {
        linear.m[12] = linear.m[13] = linear.m[14] = 0.0;
    }
    const convert::Vec3d result = convert::TransformPoint(linear, {point[0], point[1], point[2]});
    return {static_cast<float>(result.x), static_cast<float>(result.y),
            static_cast<float>(result.z)};
}

// Appends a mesh's geometry baked into root space.
void Merge(GeometryState& target, bool& empty, GeometryState part, const convert::Matrix4& bake) {
    for (VertexState& vertex : part.vertices) {
        vertex.position = Transform(bake, vertex.position, false);
        vertex.normal = Transform(bake, vertex.normal, true);
    }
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
    Walker(const cgltf_data* gltf, const convert::ModelDefinition& object, ObjectState& target,
           std::vector<std::string>& messages)
        : data(gltf), definition(object), state(target), problems(messages),
          atomic(object.kind == convert::ObjectKind::Object ||
                 object.kind == convert::ObjectKind::TimedObject) {}

    void Visit(const cgltf_node* node, const convert::Matrix4& parentToRoot, bool root,
               const std::string& owner, const std::string& parentFrame) {
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(node->extras, storage);
        const convert::Matrix4 local = root ? convert::Matrix4{} : NodeLocalGta(node);
        const convert::Matrix4 toRoot = convert::Multiply(parentToRoot, local);
        if (gtasa != nullptr && ReadDataNode(node, *gtasa, toRoot, owner)) {
            return;
        }
        std::string childOwner = owner;
        std::string frameName = parentFrame;
        if (atomic) {
            const bool damaged = gtasa != nullptr && gtasa->StringOr("state", "") == "damaged";
            childOwner = damaged ? "damaged" : owner;
            if (node->mesh != nullptr) {
                AddAtomicMesh(node, damaged ? "damaged" : "atomic", toRoot);
            }
        } else {
            frameName = AddFrame(node, gtasa, local, root, parentFrame);
        }
        for (size_t i = 0; i < node->children_count; ++i) {
            Visit(node->children[i], toRoot, false, childOwner, frameName);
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
        if (const JsonValue* collision = gtasa.Find("collision")) {
            ReadCollisionNode(node, *collision, toRoot, state.model.collision, problems);
            return true;
        }
        if (const JsonValue* corona = gtasa.Find("corona")) {
            state.effects.push_back(LightNodeKey(Origin(toRoot), node->light, *corona, problems));
            return true;
        }
        if (const JsonValue* effect = gtasa.Find("effect")) {
            state.effects.push_back(EffectNodeKey(Origin(toRoot), *effect, problems));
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
        const int rule = breakable != nullptr ? static_cast<int>(breakable->NumberOr("positionRule", 0))
                                              : 0;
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
        const JsonValue* meshExtras = ReadMeshExtras(data, node->mesh, meshStorage);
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
                         const convert::Matrix4& local, bool root, const std::string& parent) {
        FrameState frame;
        frame.name = FrameName(node, gtasa, root);
        frame.parent = root ? std::string() : parent;
        frame.local = local;
        if (node->mesh != nullptr) {
            JsonValue meshStorage;
            const JsonValue* meshExtras = ReadMeshExtras(data, node->mesh, meshStorage);
            GeometryState geometry = ReadGeometry(node->mesh, meshExtras, problems);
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
                std::string line = owner + "/" + key + ": slot " + std::to_string(a) + " " +
                                   animation.StringOr("name", "") + " " +
                                   ExactNumber(static_cast<float>(animation.NumberOr("duration", 0)));
                const JsonValue* keys = animation.Find("keys");
                for (size_t k = 0; keys != nullptr && k < keys->items.size(); ++k) {
                    line += " " + ExactNumber(static_cast<float>(keys->items[k].NumberOr("time", 0)));
                    const JsonValue* uv = keys->items[k].Find("uv");
                    for (size_t v = 0; uv != nullptr && v < uv->items.size(); ++v) {
                        line += "," + ExactNumber(static_cast<float>(uv->items[v].number));
                    }
                }
                state.uvAnimations.push_back(line);
            }
        }
    }

    const cgltf_data* data;
    const convert::ModelDefinition& definition;
    ObjectState& state;
    std::vector<std::string>& problems;
    bool atomic;
    std::map<std::string, GeometryState> atomicGeometries;
    std::map<std::string, bool> emptyGeometries;
};

// Texture references in material extras (env map, specular) that name a
// shared file by uri, by texture name.
std::map<std::string, std::string> ExtrasUris(const cgltf_data* data) {
    std::map<std::string, std::string> uris;
    for (size_t i = 0; i < data->materials_count; ++i) {
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(data->materials[i].extras, storage);
        for (const char* key : {"envMap", "specular"}) {
            const JsonValue* slot = gtasa != nullptr ? gtasa->Find(key) : nullptr;
            const std::string reference = slot != nullptr ? slot->StringOr("texture", "") : "";
            if (reference.find('/') != std::string::npos) {
                uris.emplace(ToLowerAscii(TextureRefName(reference)), reference);
            }
        }
    }
    return uris;
}

// Every texture the materials name, as the loader's dictionary holds it:
// pixels from the embedded image or the uri file, sampler of the first
// material texture that samples it.
void ReadObjectTextures(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                        const std::vector<GeometryState>& geometries,
                        std::vector<TextureState>& textures, std::vector<std::string>& problems) {
    const cgltf_data* data = glb.Data();
    std::map<std::string, const cgltf_image*> images;
    for (size_t i = 0; i < data->images_count; ++i) {
        images.emplace(ToLowerAscii(ImageTextureName(&data->images[i])), &data->images[i]);
    }
    const std::map<std::string, std::string> uris = ExtrasUris(data);
    std::map<std::string, std::string> names;
    std::map<std::string, uint32_t> sampled;
    for (const GeometryState& geometry : geometries) {
        for (const MaterialState& material : geometry.materials) {
            if (!material.texture.empty()) {
                sampled.emplace(ToLowerAscii(material.texture), material.textureFilter);
            }
            for (const std::string* name :
                 {&material.texture, &material.envTexture, &material.specularTexture}) {
                if (!name->empty()) {
                    names.emplace(ToLowerAscii(*name), *name);
                }
            }
        }
    }
    for (const auto& [key, name] : names) {
        TextureState texture;
        texture.name = name;
        const auto filter = sampled.find(key);
        texture.sampled = filter != sampled.end();
        texture.filterAddressing = texture.sampled ? filter->second : 0;
        const auto image = images.find(key);
        const auto uri = uris.find(key);
        std::vector<uint8_t> png;
        std::string error;
        bool read = false;
        if (image != images.end() && image->second->buffer_view != nullptr) {
            png = glb.ImageBytes(static_cast<size_t>(image->second - data->images));
            read = true;
        } else {
            const std::string file = image != images.end() && image->second->uri != nullptr
                                         ? std::string(image->second->uri)
                                         : (uri != uris.end() ? uri->second : std::string());
            read = !file.empty() &&
                   ReadFileBytes(glbPath.parent_path() / std::filesystem::u8path(file), png, error);
        }
        if (!read || !convert::DecodePng(png, texture.width, texture.height, texture.rgba,
                                         texture.alpha, error)) {
            problems.push_back("texture " + name + ": " +
                               (error.empty() ? std::string("no image or uri") : error));
        }
        textures.push_back(std::move(texture));
    }
}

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
            if (gtasa->NumberOr("formatVersion", 0) != 1) {
                error = "the root node has no formatVersion 1";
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
    if (const JsonValue* gtasa = ReadGtasaExtras(root->extras, storage)) {
        ReadCollisionBounds(*gtasa, state.model.collision);
    }
    Walker walker(glb.Data(), definition, state, problems);
    walker.Visit(root, convert::Matrix4{}, true, "atomic", std::string());
    walker.Finish();
    std::vector<GeometryState> all = state.model.geometries;
    all.insert(all.end(), walker.fragments.begin(), walker.fragments.end());
    ReadObjectTextures(glb, glbPath, all, state.model.textures, problems);
    return true;
}

}
