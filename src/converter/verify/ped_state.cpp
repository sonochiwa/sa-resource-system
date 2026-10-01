#include "converter/verify/ped_state.h"

#include "converter/ascii_text.h"
#include "converter/convert/ped_bones.h"
#include "converter/file_io.h"
#include "converter/verify/dff_state.h"
#include "converter/verify/glb_parts.h"
#include "ped/ped_skeleton.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <algorithm>
#include <array>
#include <set>

namespace verify {

namespace {

std::string StockName(int32_t boneId) {
    const int index = convert::StockBoneIndex(boneId);
    return index >= 0 ? convert::kStockBones[static_cast<size_t>(index)].name : std::string();
}

// Rewrites a vertex's bone indices through the map, keeping the canonical order.
void RemapBones(GeometryState& geometry, const std::vector<int>& stockOf) {
    for (VertexState& vertex : geometry.vertices) {
        std::array<uint8_t, 4> bones{};
        for (size_t i = 0; i < 4; ++i) {
            const size_t bone = vertex.bones[i];
            bones[i] = static_cast<uint8_t>(bone < stockOf.size() ? stockOf[bone] : 0);
        }
        SetSkin(vertex, bones, vertex.weights);
    }
}

convert::Matrix4 StoredInverseBind(const std::array<uint32_t, 16>& words) {
    convert::Matrix4 matrix;
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 3; ++row) {
            matrix.At(row, column) =
                formats::MatrixFloat(words[static_cast<size_t>(column * 4 + row)]);
        }
    }
    return matrix;
}

void AddReferenceFrames(const convert::SourceModel& model, PedState& state,
                        std::vector<std::string>& explanations) {
    state.model.frames.push_back(FrameState{});
    for (size_t frame = 1; frame < model.frames.size(); ++frame) {
        const convert::SourceFrame& source = model.frames[frame];
        FrameState result;
        result.name = StockName(source.hanim.id);
        const size_t parent = static_cast<size_t>(source.parent);
        result.parent = parent == 0 ? std::string() : StockName(model.frames[parent].hanim.id);
        result.local = convert::FromRwFrame(source.matrix);
        if (source.name != result.name) {
            explanations.push_back("vanilla frame '" + source.name + "' (bone " +
                                   std::to_string(source.hanim.id) + ") is named '" +
                                   result.name + "' by the loader (format.md 6.1)");
        }
        state.model.frames.push_back(result);
    }
    state.model.frames[static_cast<size_t>(model.atomics[0].frame)].geometry = 0;
}

// A material texture the TXD lacks is found nowhere when the game loads the
// ped, so the material ends up untextured, as the converter writes it.
void DropMissingTextures(const convert::TextureDictionary& modelTextures, GeometryState& geometry,
                         std::vector<std::string>& explanations) {
    for (MaterialState& material : geometry.materials) {
        if (!material.texture.empty() && modelTextures.Find(material.texture) == nullptr) {
            explanations.push_back("material texture " + material.texture +
                                   " is not in the TXD; the game loads the material without it");
            material.texture.clear();
        }
    }
}

// Nearest ancestor of a node that becomes a frame: a joint or the root.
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

const cgltf_node* FindSkinnedMesh(const cgltf_data* data, std::string& error) {
    const cgltf_node* found = nullptr;
    for (size_t i = 0; i < data->nodes_count; ++i) {
        const cgltf_node& node = data->nodes[i];
        if (node.mesh != nullptr && node.skin != nullptr) {
            if (found != nullptr) {
                error = "more than one skinned mesh node";
                return nullptr;
            }
            found = &node;
        }
    }
    if (found == nullptr) {
        error = "no skinned mesh node";
    }
    return found;
}

bool ReadJointIds(const cgltf_skin& skin, std::vector<int32_t>& boneIds, std::string& error) {
    std::set<int32_t> seen;
    for (size_t i = 0; i < skin.joints_count; ++i) {
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(skin.joints[i]->extras, storage);
        const int32_t boneId =
            gtasa != nullptr ? static_cast<int32_t>(gtasa->NumberOr("boneId", -1.0)) : -1;
        if (convert::StockBoneIndex(boneId) < 0 || !seen.insert(boneId).second) {
            error = std::string("joint ") + (skin.joints[i]->name ? skin.joints[i]->name : "") +
                    " has no stock boneId or repeats one";
            return false;
        }
        boneIds.push_back(boneId);
    }
    if (boneIds.size() != convert::kStockBoneCount) {
        error = "the skin has " + std::to_string(boneIds.size()) + " joints, not the stock " +
                std::to_string(convert::kStockBoneCount);
        return false;
    }
    return true;
}

// Frames of the root and the joints, transforms relative to the root.
void AddGlbFrames(const cgltf_node* root, const cgltf_skin& skin,
                  const std::vector<int32_t>& boneIds, PedState& state) {
    std::set<const cgltf_node*> frames = {root};
    for (size_t i = 0; i < skin.joints_count; ++i) {
        frames.insert(skin.joints[i]);
    }
    const convert::Matrix4 toRoot = convert::InverseAffine(WorldGta(root));
    const auto relative = [&](const cgltf_node* node) {
        return node == root || node == nullptr ? convert::Matrix4{}
                                               : convert::Multiply(toRoot, WorldGta(node));
    };
    state.model.frames.push_back(FrameState{});
    for (size_t i = 0; i < skin.joints_count; ++i) {
        const cgltf_node* joint = skin.joints[i];
        const cgltf_node* parent = FrameAncestor(joint, frames);
        FrameState frame;
        frame.name = StockName(boneIds[i]);
        for (size_t j = 0; j < skin.joints_count; ++j) {
            frame.parent = skin.joints[j] == parent ? StockName(boneIds[j]) : frame.parent;
        }
        frame.local = convert::Multiply(convert::InverseAffine(relative(parent)), relative(joint));
        state.model.frames.push_back(frame);
    }
}

// The HAnim nodes the loader derives from the joint tree.
bool ReadHierarchy(const cgltf_node* root, const cgltf_skin& skin,
                   const std::vector<int32_t>& boneIds, PedState& state, std::string& error) {
    std::set<const cgltf_node*> frames = {root};
    frames.insert(skin.joints, skin.joints + skin.joints_count);
    std::array<int, ped::kStockBoneCount> parents{};
    for (size_t i = 0; i < skin.joints_count; ++i) {
        const cgltf_node* parent = FrameAncestor(skin.joints[i], frames);
        int stockParent = -1;
        for (size_t j = 0; j < skin.joints_count; ++j) {
            stockParent = skin.joints[j] == parent ? ped::StockBoneIndex(boneIds[j]) : stockParent;
        }
        parents[static_cast<size_t>(ped::StockBoneIndex(boneIds[i]))] = stockParent;
    }
    return ped::HierarchyOfTree(parents, state.hierarchy, error);
}

// The skin's inverse bind matrices in stock bone order, GTA axes; identity
// without an accessor (glTF default).
void ReadInverseBinds(const cgltf_skin& skin, const std::vector<int32_t>& boneIds,
                      PedState& state) {
    size_t components = 0;
    const std::vector<float> inverse =
        skin.inverse_bind_matrices != nullptr
            ? gltf::ReadFloats(skin.inverse_bind_matrices, components)
            : std::vector<float>();
    for (const convert::StockBone& bone : convert::kStockBones) {
        state.boneIds.push_back(bone.boneId);
        convert::Matrix4 matrix;
        ped::MatrixWords words{};
        for (size_t j = 0; j < boneIds.size(); ++j) {
            if (boneIds[j] != bone.boneId) {
                continue;
            }
            words = JointWords(skin.joints[j]);
            for (size_t k = 0; k < 16 && inverse.size() >= (j + 1) * 16; ++k) {
                matrix.m[k] = inverse[j * 16 + k];
            }
        }
        state.inverseBinds.push_back(convert::GltfToGta(matrix));
        state.inverseBindWords.push_back(words);
    }
}

// The header the loader writes: from the joint whose frame carries the
// hierarchy, the first node's.
void ReadHeader(const cgltf_skin& skin, const std::vector<int32_t>& boneIds, PedState& state) {
    for (size_t j = 0; j < boneIds.size() && !state.hierarchy.empty(); ++j) {
        if (boneIds[j] == state.hierarchy.front().boneId) {
            state.header = JointHeader(skin.joints[j]);
        }
    }
}

}

ped::MatrixWords JointWords(const cgltf_node* joint) {
    JsonValue storage;
    const JsonValue* gtasa = ReadGtasaExtras(joint->extras, storage);
    const JsonValue* words = gtasa != nullptr ? gtasa->Find("inverseBindWords") : nullptr;
    ped::MatrixWords result{};
    for (size_t w = 0; words != nullptr && words->items.size() == result.size() &&
                       w < result.size();
         ++w) {
        result[w] = static_cast<uint32_t>(words->items[w].number);
    }
    return result;
}

ped::HAnimHeader JointHeader(const cgltf_node* joint) {
    JsonValue storage;
    const JsonValue* gtasa = ReadGtasaExtras(joint->extras, storage);
    ped::HAnimHeader header;
    if (gtasa != nullptr) {
        header.flags = static_cast<uint32_t>(gtasa->NumberOr("hierarchyFlags", 0));
        header.keyFrameSize = static_cast<int32_t>(gtasa->NumberOr("keyFrameSize", 36));
    }
    return header;
}

ped::MatrixWords StoredWords(const std::array<uint32_t, 16>& matrix) {
    return {matrix[3], matrix[7], matrix[11], matrix[15]};
}

ped::HAnimHeader StoredHeader(const formats::HAnimFrame& hanim) {
    return {hanim.hierarchyFlags, hanim.keyFrameSize};
}

void BuildPedReference(const convert::SourceModel& model,
                       const convert::PedSkeletonFrames& skeleton,
                       const convert::TextureDictionary& modelTextures, PedState& state,
                       std::vector<std::string>& explanations) {
    AddReferenceFrames(model, state, explanations);
    const formats::HAnimFrame& hanim =
        model.frames[static_cast<size_t>(skeleton.hierarchyFrame)].hanim;
    const std::vector<formats::HAnimNode>& nodes = hanim.nodes;
    state.header = StoredHeader(hanim);
    std::vector<int> stockOf;
    for (const formats::HAnimNode& node : nodes) {
        stockOf.push_back(convert::StockBoneIndex(node.id));
        state.hierarchy.push_back({node.id, node.flags});
    }
    GeometryState geometry = DescribeGeometry(model.geometries[0], model.atomics[0]);
    RemapBones(geometry, stockOf);
    DropMissingTextures(modelTextures, geometry, explanations);
    state.model.geometries.push_back(std::move(geometry));
    const convert::TextureDictionary noShared;
    DescribeTextures(state.model.geometries, noShared, modelTextures, state.model.textures);
    DescribeLooseTextures(state.model.textures, modelTextures, state.model.looseTextures);
    const formats::Skin& skin = model.geometries[0].skin;
    for (const convert::StockBone& bone : convert::kStockBones) {
        state.boneIds.push_back(bone.boneId);
        for (size_t i = 0; i < nodes.size() && i < skin.inverseBindMatrices.size(); ++i) {
            if (nodes[i].id == bone.boneId) {
                state.inverseBinds.push_back(StoredInverseBind(skin.inverseBindMatrices[i]));
                state.inverseBindWords.push_back(StoredWords(skin.inverseBindMatrices[i]));
            }
        }
    }
}

bool BuildPedGlbState(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                      PedState& state, std::vector<std::string>& problems,
                      std::string& error) {
    const cgltf_data* data = glb.Data();
    const cgltf_node* root = FindRoot(data, error);
    const cgltf_node* meshNode = root != nullptr ? FindSkinnedMesh(data, error) : nullptr;
    std::vector<int32_t> boneIds;
    if (meshNode == nullptr || !ReadJointIds(*meshNode->skin, boneIds, error)) {
        return false;
    }
    const cgltf_skin& skin = *meshNode->skin;
    AddGlbFrames(root, skin, boneIds, state);
    std::string hierarchyError;
    if (!ReadHierarchy(root, skin, boneIds, state, hierarchyError)) {
        problems.push_back("the loader rejects the skeleton: " + hierarchyError);
    }
    ReadHeader(skin, boneIds, state);
    std::set<const cgltf_node*> frames = {root};
    frames.insert(skin.joints, skin.joints + skin.joints_count);
    const cgltf_node* atomicFrame = FrameAncestor(meshNode, frames);
    size_t atomicIndex = 0;
    for (size_t i = 0; i < skin.joints_count; ++i) {
        atomicIndex = skin.joints[i] == atomicFrame ? i + 1 : atomicIndex;
    }
    state.model.frames[atomicIndex].geometry = 0;
    std::vector<int> boneOfJoint;
    for (int32_t boneId : boneIds) {
        boneOfJoint.push_back(convert::StockBoneIndex(boneId));
    }
    JsonValue storage;
    state.model.geometries.push_back(ReadGeometry(
        meshNode->mesh, ReadGtasaExtras(meshNode->mesh->extras, storage), problems, boneOfJoint));
    ReadTextures(glb, glbPath, state.model.geometries, state.model.textures, problems);
    ReadLooseTextures(glbPath.parent_path(), state.model.looseTextures, problems);
    ReadInverseBinds(skin, boneIds, state);
    return true;
}

}
