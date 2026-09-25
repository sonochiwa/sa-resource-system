#include "converter/verify/glb_state.h"

#include "converter/verify/glb_parts.h"
#include "converter/verify/loader_frames.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

namespace verify {

namespace {

convert::PartRole ReadPart(const JsonValue* gtasa) {
    convert::PartRole part;
    if (gtasa == nullptr) {
        return part;
    }
    part.role = gtasa->StringOr("role", "");
    part.side = gtasa->StringOr("side", "");
    part.index = static_cast<int>(gtasa->NumberOr("index", 0));
    part.motion = gtasa->StringOr("motion", "");
    part.dummy = gtasa->StringOr("dummy", "");
    part.upgradeSlot = gtasa->StringOr("upgradeSlot", "");
    part.state = gtasa->StringOr("state", "");
    part.lod = gtasa->StringOr("lod", "");
    return part;
}

bool HasMeaning(const cgltf_node* node) {
    JsonValue storage;
    if (node->mesh != nullptr || ReadGtasaExtras(node->extras, storage) != nullptr) {
        return true;
    }
    for (size_t i = 0; i < node->children_count; ++i) {
        if (HasMeaning(node->children[i])) {
            return true;
        }
    }
    return false;
}

class Walker {
public:
    Walker(ModelState& target, std::vector<TreeNode>& treeNodes,
           std::vector<GeometryState>& rawGeometries, std::vector<std::string>& messages)
        : state(target), tree(treeNodes), geometries(rawGeometries), problems(messages) {}

    // Nodes without GTA meaning have none below them either, so dropping one
    // drops its subtree and no transform needs baking into descendants.
    void Visit(const cgltf_node* node, int parent, const convert::Matrix4& toRoot, bool root) {
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(node->extras, storage);
        const convert::Matrix4 local = root ? convert::Matrix4{} : NodeLocalGta(node);
        const convert::Matrix4 nodeToRoot = convert::Multiply(toRoot, local);
        if (gtasa != nullptr && ReadSpecialNode(node, *gtasa, nodeToRoot)) {
            return;
        }
        if (!root && !HasMeaning(node)) {
            return;
        }
        TreeNode entry;
        entry.name = StripBlenderSuffix(node->name != nullptr ? node->name : "");
        entry.part = ReadPart(gtasa);
        entry.root = root;
        entry.parent = parent;
        entry.local = local;
        if (node->mesh != nullptr) {
            JsonValue meshStorage;
            const JsonValue* meshExtras = ReadGtasaExtras(node->mesh->extras, meshStorage);
            entry.geometry = static_cast<int>(geometries.size());
            geometries.push_back(ReadGeometry(node->mesh, meshExtras, problems));
        }
        const int index = static_cast<int>(tree.size());
        tree.push_back(entry);
        for (size_t i = 0; i < node->children_count; ++i) {
            Visit(node->children[i], index, nodeToRoot, false);
        }
    }

private:
    bool ReadSpecialNode(const cgltf_node* node, const JsonValue& gtasa,
                         const convert::Matrix4& nodeToRoot) {
        if (const JsonValue* collision = gtasa.Find("collision")) {
            ReadCollisionNode(node, *collision, nodeToRoot, state.collision, problems);
            return true;
        }
        if (const JsonValue* corona = gtasa.Find("corona")) {
            ReadLightNode(node, *corona, nodeToRoot, state.lights, problems);
            return true;
        }
        if (gtasa.Find("effect") != nullptr) {
            problems.push_back("node " + std::string(node->name ? node->name : "") +
                               ": effect nodes are not verified");
            return true;
        }
        return false;
    }

    ModelState& state;
    std::vector<TreeNode>& tree;
    std::vector<GeometryState>& geometries;
    std::vector<std::string>& problems;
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
            if (gtasa->NumberOr("formatVersion", 0) != 1) {
                error = "the root node has no formatVersion 1";
                return nullptr;
            }
        }
    }
    if (root == nullptr && error.empty()) {
        error = "no node has role root";
    }
    return root;
}

}

bool BuildGlbState(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                   convert::VehicleClass vehicleClass, const std::string& modelName,
                   ModelState& state, std::vector<std::string>& problems, std::string& error) {
    const cgltf_node* root = FindRoot(glb.Data(), error);
    if (root == nullptr) {
        return false;
    }
    JsonValue storage;
    if (const JsonValue* gtasa = ReadGtasaExtras(root->extras, storage)) {
        ReadCollisionBounds(*gtasa, state.collision);
    }
    std::vector<TreeNode> tree;
    std::vector<GeometryState> geometries;
    Walker(state, tree, geometries, problems).Visit(root, -1, convert::Matrix4{}, true);
    LoaderFrames frames = BuildLoaderFrames(tree, geometries, vehicleClass, modelName, problems);
    state.frames = std::move(frames.frames);
    state.geometries = std::move(frames.geometries);
    ReadTextures(glb, glbPath, state.geometries, state.textures, problems);
    return true;
}

}
