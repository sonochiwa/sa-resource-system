#include "converter/verify/clump_state.h"

#include "converter/convert/skin_data.h"
#include "converter/verify/dff_state.h"
#include "converter/verify/glb_parts.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <algorithm>
#include <cstddef>
#include <map>
#include <set>

namespace verify {

namespace {

// A base colour texture the TXD lacks is found nowhere when the game loads
// the model (it has no parent dictionary), so the material ends up without
// it, as the converter writes it. Effect textures keep their names.
void DropMissingTextures(const convert::TextureDictionary& modelTextures,
                         const convert::TextureDictionary& vehicleTextures, GeometryState& geometry,
                         std::vector<std::string>& explanations) {
    const auto missing = [&](const std::string& name) {
        return !name.empty() && modelTextures.Find(name) == nullptr &&
               vehicleTextures.Find(name) == nullptr;
    };
    for (MaterialState& material : geometry.materials) {
        if (missing(material.texture)) {
            explanations.push_back("material texture " + material.texture +
                                   " is not in the TXD; the game loads the material without it");
            material.texture.clear();
        }
    }
}

bool InSubtree(const cgltf_node* node, const cgltf_node* root) {
    for (const cgltf_node* current = node; current != nullptr; current = current->parent) {
        if (current == root) {
            return true;
        }
    }
    return false;
}

bool IsJoint(const cgltf_skin* skin, const cgltf_node* node) {
    return skin != nullptr && node != nullptr &&
           std::find(skin->joints, skin->joints + skin->joints_count, node) !=
               skin->joints + skin->joints_count;
}

// Frames depth first in child order from the root, as the loader creates
// them (cutscene/clump_plan.cpp); the nodes array orders atomics, not frames.
std::vector<const cgltf_node*> FrameOrder(const cgltf_data* data, const cgltf_node* root,
                                          const std::set<const cgltf_node*>& frames) {
    std::vector<const cgltf_node*> order;
    std::vector<const cgltf_node*> pending = {root};
    while (!pending.empty()) {
        const cgltf_node* node = pending.back();
        pending.pop_back();
        if (frames.count(node) != 0) {
            order.push_back(node);
        }
        for (size_t i = node->children_count; i-- > 0;) {
            pending.push_back(node->children[i]);
        }
    }
    for (size_t i = 0; i < data->nodes_count; ++i) {
        const cgltf_node* node = &data->nodes[i];
        if (frames.count(node) != 0 && std::find(order.begin(), order.end(), node) == order.end()) {
            order.push_back(node);
        }
    }
    return order;
}

const cgltf_node* FrameAncestor(const cgltf_node* node, const std::set<const cgltf_node*>& frames) {
    for (const cgltf_node* parent = node->parent; parent != nullptr; parent = parent->parent) {
        if (frames.count(parent) != 0) {
            return parent;
        }
    }
    return nullptr;
}

convert::Matrix4 WorldGta(const cgltf_node* node) {
    convert::Matrix4 world;
    for (const cgltf_node* current = node; current != nullptr; current = current->parent) {
        world = convert::Multiply(NodeLocalGta(current), world);
    }
    return world;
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
            root = &data->nodes[i];
        }
    }
    if (root == nullptr) {
        error = "no node has role root";
    }
    return root;
}

std::string FrameName(const cgltf_node* node, const cgltf_node* root) {
    return node == root || node->name == nullptr ? std::string()
                                                 : StripBlenderSuffix(node->name);
}

// The skin that orders the HAnim nodes: the skinned mesh's, else the first.
const cgltf_skin* HierarchySkin(const cgltf_data* data, std::string& error) {
    const cgltf_skin* skin = nullptr;
    for (size_t i = 0; i < data->nodes_count; ++i) {
        const cgltf_node& node = data->nodes[i];
        if (node.mesh != nullptr && node.skin != nullptr) {
            if (skin != nullptr && skin != node.skin) {
                error = "skinned meshes use different skins";
                return nullptr;
            }
            skin = node.skin;
        }
    }
    return skin != nullptr || data->skins_count == 0 ? skin : &data->skins[0];
}

void ReadSkin(const cgltf_skin& skin, bool skinned, const cgltf_node* root, ClumpState& state) {
    size_t components = 0;
    const std::vector<float> inverse =
        skinned && skin.inverse_bind_matrices != nullptr
            ? gltf::ReadFloats(skin.inverse_bind_matrices, components)
            : std::vector<float>();
    for (size_t j = 0; j < skin.joints_count; ++j) {
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(skin.joints[j]->extras, storage);
        state.skinned.boneIds.push_back(
            gtasa != nullptr ? static_cast<int32_t>(gtasa->NumberOr("boneId", -1.0)) : -1);
        state.nodeFrames.push_back(FrameName(skin.joints[j], root));
        if (skinned) {
            convert::Matrix4 matrix;
            for (size_t k = 0; k < 16 && inverse.size() >= (j + 1) * 16; ++k) {
                matrix.m[k] = inverse[j * 16 + k];
            }
            state.skinned.inverseBinds.push_back(convert::GltfToGta(matrix));
            state.skinned.inverseBindWords.push_back(JointWords(skin.joints[j]));
        }
    }
    if (skin.joints_count > 0) {
        state.skinned.header = JointHeader(skin.joints[0]);
    }
}

}

void BuildClumpReference(const convert::SourceModel& model,
                         const convert::ClumpSkeleton& skeleton,
                         const convert::TextureDictionary& modelTextures, size_t ownCount,
                         const convert::TextureDictionary& vehicleTextures,
                         const std::string& modelName, ClumpState& state,
                         std::vector<std::string>& explanations) {
    ModelState& result = state.skinned.model;
    for (size_t frame = 0; frame < model.frames.size(); ++frame) {
        const convert::SourceFrame& source = model.frames[frame];
        FrameState described;
        if (frame > 0) {
            described.name = source.name;
            const size_t parent = static_cast<size_t>(source.parent);
            described.parent = parent == 0 ? std::string() : model.frames[parent].name;
            described.local = convert::FromRwFrame(source.matrix);
        }
        result.frames.push_back(described);
    }
    const std::vector<convert::AtomicNode> placed =
        convert::PlaceClumpAtomics(model, convert::JointFrames(model, skeleton), modelName);
    // The glb reader meets the meshes on frame nodes before those of the
    // nodes below them.
    for (const bool onFrame : {true, false}) {
        for (size_t a = 0; a < model.atomics.size(); ++a) {
            if (placed[a].onFrame != onFrame) {
                continue;
            }
            const convert::SourceAtomic& atomic = model.atomics[a];
            GeometryState geometry = DescribeGeometry(
                model.geometries[static_cast<size_t>(atomic.geometry)], atomic);
            DropMissingTextures(modelTextures, vehicleTextures, geometry, explanations);
            const int index = static_cast<int>(result.geometries.size());
            result.geometries.push_back(std::move(geometry));
            const size_t frame = static_cast<size_t>(atomic.frame);
            if (!placed[a].newFrame) {
                AddAtomic(result.frames[frame], index);
                continue;
            }
            explanations.push_back("atomic " + std::to_string(a) + " of frame " +
                                   model.frames[frame].name + " is on child frame " +
                                   placed[a].name + " at identity; a glTF node holds one mesh");
            FrameState child;
            child.name = placed[a].name;
            child.parent = result.frames[frame].name;
            child.geometry = index;
            result.frames.push_back(child);
        }
    }
    DescribeTextures(result.geometries, vehicleTextures, modelTextures, result.textures);
    convert::TextureDictionary own;
    own.textures.assign(modelTextures.textures.begin(),
                        modelTextures.textures.begin() + static_cast<std::ptrdiff_t>(ownCount));
    DescribeLooseTextures(result.textures, own, result.looseTextures);
    for (int frame : skeleton.nodeFrames) {
        const convert::SourceFrame& source = model.frames[static_cast<size_t>(frame)];
        state.skinned.boneIds.push_back(source.hanim.id);
        state.nodeFrames.push_back(source.name);
    }
    if (skeleton.hierarchyFrame >= 0) {
        state.skinned.header =
            StoredHeader(model.frames[static_cast<size_t>(skeleton.hierarchyFrame)].hanim);
    }
    for (const convert::SourceGeometry& geometry : model.geometries) {
        for (size_t i = 0; geometry.hasSkin && i < geometry.skin.inverseBindMatrices.size(); ++i) {
            state.skinned.inverseBinds.push_back(
                convert::GltfToGta(convert::StoredMatrix(geometry.skin.inverseBindMatrices[i])));
            state.skinned.inverseBindWords.push_back(
                StoredWords(geometry.skin.inverseBindMatrices[i]));
        }
    }
}

bool BuildClumpGlbState(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                        ClumpState& state, std::vector<std::string>& problems,
                        std::string& error) {
    const cgltf_data* data = glb.Data();
    const cgltf_node* root = FindRoot(data, error);
    if (root == nullptr) {
        return false;
    }
    const cgltf_skin* skin = HierarchySkin(data, error);
    if (!error.empty()) {
        return false;
    }
    // Every node of the root's subtree is a frame except data nodes, skinned
    // meshes and mesh-only leaves below a joint (format.md 5.3); a data node's
    // mesh is no atomic.
    std::set<const cgltf_node*> frames = {root};
    std::set<const cgltf_node*> dataNodes;
    for (size_t i = 0; i < data->nodes_count; ++i) {
        const cgltf_node* node = &data->nodes[i];
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(node->extras, storage);
        const bool dataNode = gtasa != nullptr && (gtasa->Find("effect") != nullptr ||
                                                   gtasa->Find("corona") != nullptr ||
                                                   gtasa->Find("collision") != nullptr ||
                                                   gtasa->StringOr("role", "") == "breakable");
        const bool boneMesh = node->mesh != nullptr && node->skin == nullptr &&
                              node->children_count == 0 && gtasa == nullptr &&
                              IsJoint(skin, node->parent);
        if (IsJoint(skin, node) ||
            (InSubtree(node, root) && !dataNode && node->skin == nullptr && !boneMesh)) {
            frames.insert(node);
        } else if (dataNode) {
            dataNodes.insert(node);
        }
    }
    const convert::Matrix4 toRoot = convert::InverseAffine(WorldGta(root));
    ModelState& result = state.skinned.model;
    std::map<const cgltf_node*, size_t> frameIndex;
    for (const cgltf_node* node : FrameOrder(data, root, frames)) {
        FrameState frame;
        frame.name = FrameName(node, root);
        const cgltf_node* parent = node == root ? nullptr : FrameAncestor(node, frames);
        frame.parent = parent == nullptr ? std::string() : FrameName(parent, root);
        if (node != root) {
            const convert::Matrix4 parentToRoot =
                parent == root || parent == nullptr
                    ? convert::Matrix4{}
                    : convert::Multiply(toRoot, WorldGta(parent));
            frame.local = convert::Multiply(convert::InverseAffine(parentToRoot),
                                            convert::Multiply(toRoot, WorldGta(node)));
        }
        frameIndex[node] = result.frames.size();
        result.frames.push_back(frame);
    }
    for (size_t i = 0; i < data->nodes_count; ++i) {
        const cgltf_node* node = &data->nodes[i];
        if (node->mesh == nullptr || !InSubtree(node, root) || dataNodes.count(node) != 0) {
            continue;
        }
        const cgltf_node* owner = frames.count(node) != 0 ? node : FrameAncestor(node, frames);
        FrameState& frame = result.frames[frameIndex.at(owner)];
        std::vector<int> boneOfJoint;
        for (size_t j = 0; node->skin != nullptr && j < node->skin->joints_count; ++j) {
            boneOfJoint.push_back(static_cast<int>(j));
        }
        JsonValue storage;
        AddAtomic(frame, static_cast<int>(result.geometries.size()));
        result.geometries.push_back(ReadGeometry(
            node->mesh, ReadGtasaExtras(node->mesh->extras, storage), problems, boneOfJoint));
    }
    if (skin != nullptr) {
        bool skinned = false;
        for (size_t i = 0; i < data->nodes_count; ++i) {
            skinned = skinned || (data->nodes[i].mesh != nullptr && data->nodes[i].skin == skin);
        }
        ReadSkin(*skin, skinned, root, state);
    }
    ReadTextures(glb, glbPath, result.geometries, result.textures, problems);
    ReadLooseTextures(glbPath.parent_path(), result.looseTextures, problems);
    return true;
}

}
