#include "converter/verify/glb_state.h"

#include "converter/verify/glb_parts.h"
#include "converter/verify/loader_frames.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

namespace verify {

namespace {

model::NodeExtras ReadPart(const JsonValue* gtasa) {
    model::NodeExtras part;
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

class Walker {
public:
    Walker(const cgltf_data* gltf, ModelState& target, std::vector<TreeNode>& treeNodes,
           std::vector<GeometryState>& rawGeometries, std::vector<std::string>& messages)
        : data(gltf), state(target), tree(treeNodes), geometries(rawGeometries),
          problems(messages) {}

    // Every node below the root except data nodes joins the tree; the frame
    // rules decide which ones become frames and which only pass a transform.
    void Visit(const cgltf_node* node, int parent, const convert::Matrix4& toRoot, bool root) {
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(node->extras, storage);
        const convert::Matrix4 local = root ? convert::Matrix4{} : NodeLocalGta(node);
        const convert::Matrix4 nodeToRoot = convert::Multiply(toRoot, local);
        if (gtasa != nullptr && ReadSpecialNode(node, *gtasa, nodeToRoot)) {
            return;
        }
        TreeNode entry;
        entry.name = StripBlenderSuffix(node->name != nullptr ? node->name : "");
        entry.part = ReadPart(gtasa);
        entry.renderPath = gtasa != nullptr ? gtasa->StringOr("renderPath", "") : "";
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
        if (gtasa.Find("collision") != nullptr) {
            state.collision.present = true;
            return true;
        }
        if (gtasa.Find("corona") != nullptr || gtasa.Find("effect") != nullptr) {
            ReadEffectNode(node, gtasa, nodeToRoot, state.effects, problems);
            return true;
        }
        return false;
    }

    const cgltf_data* data;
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
        }
    }
    if (root == nullptr && error.empty()) {
        error = "no node has role root";
    }
    return root;
}

}

std::string StripBlenderSuffix(const std::string& name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot + 4 != name.size()) {
        return name;
    }
    for (size_t i = dot + 1; i < name.size(); ++i) {
        if (name[i] < '0' || name[i] > '9') {
            return name;
        }
    }
    return name.substr(0, dot);
}

bool BuildGlbState(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                   vehicle::VehicleClass vehicleClass, const std::string& modelName,
                   ModelState& state, std::vector<std::string>& problems, std::string& error) {
    const cgltf_node* root = FindRoot(glb.Data(), error);
    if (root == nullptr) {
        return false;
    }
    JsonValue storage;
    const JsonValue* gtasa = ReadGtasaExtras(root->extras, storage);
    state.collision.present = gtasa != nullptr && gtasa->Find("collisionBounds") != nullptr;
    std::vector<TreeNode> tree;
    std::vector<GeometryState> geometries;
    Walker walker(glb.Data(), state, tree, geometries, problems);
    walker.Visit(root, -1, convert::Matrix4{}, true);
    std::string collisionError;
    if (state.collision.present && !CompileGlbCollision(glbPath, CollisionPath::kClumpChunk,
                                                        state.collision, collisionError)) {
        problems.push_back("the loader rejects the collision: " + collisionError);
    }
    LoaderFrames frames = BuildLoaderFrames(tree, geometries, vehicleClass, modelName, problems);
    state.frames = std::move(frames.frames);
    state.geometries = std::move(frames.geometries);
    ReadTextures(glb, glbPath, state.geometries, state.textures, problems);
    ReadUnusedTextures(glb, glbPath, state.unusedTextures, problems);
    ReadPaintjobs(glb, glbPath, state.paintjobs, problems);
    return true;
}

}
