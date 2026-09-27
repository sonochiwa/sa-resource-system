#include "converter/convert/ped_scene.h"

#include "converter/convert/mesh_builder.h"
#include "converter/convert/ped_bones.h"
#include "converter/convert/skeleton_extras.h"
#include "converter/convert/transform.h"

#include <algorithm>
#include <set>

namespace convert {

namespace {

// rpHANIMSTDKEYFRAMESIZE, the key frame size of every vanilla hierarchy.
constexpr int32_t kStandardKeyFrameSize = 36;
constexpr double kIdentityTolerance = 1e-6;

std::string FrameLabel(const SourceModel& model, int frame) {
    return "frame " + std::to_string(frame) + " '" + model.frames[static_cast<size_t>(frame)].name +
           "'";
}

bool CheckAtomic(const SourceModel& model, std::string& error) {
    if (model.atomics.size() != 1 || model.geometries.size() != 1) {
        error = std::to_string(model.atomics.size()) + " atomics and " +
                std::to_string(model.geometries.size()) + " geometries; a ped has one of each";
        return false;
    }
    if (!model.geometries[0].hasSkin) {
        error = "the geometry has no skin";
        return false;
    }
    if (model.frames.empty() || model.frames[0].parent != -1 ||
        (model.frames[0].hasHAnim && model.frames[0].hanim.id != -1)) {
        error = "frame 0 is not an unnumbered clump root";
        return false;
    }
    return true;
}

// Flags the loader derives for a node in HAnim order: push when a later node
// shares its parent, pop when no node has it as parent.
uint32_t DerivedNodeFlags(const std::vector<int>& parents, size_t node) {
    uint32_t flags = 0;
    for (size_t other = node + 1; other < parents.size(); ++other) {
        flags |= parents[other] == parents[node] ? formats::kHAnimPush : 0;
    }
    const bool leaf = std::find(parents.begin(), parents.end(), static_cast<int>(node)) ==
                      parents.end();
    return flags | (leaf ? formats::kHAnimPop : 0);
}

void NoteParents(const SourceModel& model, std::vector<std::string>& notes) {
    for (size_t frame = 1; frame < model.frames.size(); ++frame) {
        const int32_t boneId = model.frames[frame].hanim.id;
        const SourceFrame& parent = model.frames[static_cast<size_t>(model.frames[frame].parent)];
        const int32_t parentId = parent.hasHAnim ? parent.hanim.id : -1;
        const int32_t stockParent =
            kStockBones[static_cast<size_t>(StockBoneIndex(boneId))].parentBoneId;
        if (parentId != stockParent) {
            notes.push_back("bone " + std::to_string(boneId) + " hangs below bone " +
                            std::to_string(parentId) + " instead of " +
                            std::to_string(stockParent) + " (format.md 6.1)");
        }
    }
}

void NoteHierarchy(const SourceModel& model, const PedSkeletonFrames& skeleton,
                   std::vector<std::string>& notes) {
    const formats::HAnimFrame& hanim =
        model.frames[static_cast<size_t>(skeleton.hierarchyFrame)].hanim;
    if (hanim.hierarchyFlags != 0 || hanim.keyFrameSize != kStandardKeyFrameSize) {
        notes.push_back("HAnim hierarchy flags " + std::to_string(hanim.hierarchyFlags) +
                        " and key frame size " + std::to_string(hanim.keyFrameSize) +
                        " are not stored; the loader writes 0 and 36");
    }
    std::vector<int> parents;
    for (int frame : skeleton.nodeFrames) {
        const int parentFrame = model.frames[static_cast<size_t>(frame)].parent;
        const auto found = std::find(skeleton.nodeFrames.begin(), skeleton.nodeFrames.end(),
                                     parentFrame);
        parents.push_back(found == skeleton.nodeFrames.end()
                              ? -1
                              : static_cast<int>(found - skeleton.nodeFrames.begin()));
    }
    for (size_t i = 0; i < hanim.nodes.size(); ++i) {
        const formats::HAnimNode& node = hanim.nodes[i];
        if (node.index != static_cast<int32_t>(i) || node.flags != DerivedNodeFlags(parents, i)) {
            notes.push_back("HAnim node " + std::to_string(i) + " (bone " +
                            std::to_string(node.id) +
                            "): index or push/pop flags differ from the ones the loader derives");
        }
    }
}

// Merges influences that name one bone twice into the first of them; the
// engine sums them anyway, and Blender keeps only one of them. Returns the
// number of vertices changed.
size_t MergeRepeatedBones(formats::Skin& skin) {
    size_t changed = 0;
    for (size_t v = 0; v < skin.indices.size(); ++v) {
        std::array<uint8_t, 4>& bones = skin.indices[v];
        std::array<float, 4>& weights = skin.weights[v];
        bool merged = false;
        for (size_t i = 0; i < 4; ++i) {
            for (size_t j = i + 1; j < 4; ++j) {
                if (weights[i] != 0.0f && weights[j] != 0.0f && bones[i] == bones[j]) {
                    weights[i] += weights[j];
                    weights[j] = 0.0f;
                    bones[j] = 0;
                    merged = true;
                }
            }
        }
        changed += merged ? 1 : 0;
    }
    return changed;
}

// The glTF form of a stored RwMatrix: right, up, at and position columns.
Matrix4 StoredMatrix(const std::array<uint32_t, 16>& words) {
    Matrix4 matrix;
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 3; ++row) {
            matrix.At(row, column) =
                formats::MatrixFloat(words[static_cast<size_t>(column * 4 + row)]);
        }
    }
    return GtaToGltf(matrix);
}

class PedSceneBuilder {
public:
    PedSceneBuilder(const SourceModel& source, gltf::Document& target)
        : model(source), document(target) {}

    void AddNodes(const std::string& modelName) {
        gltf::Node root;
        root.name = modelName;
        root.extras = RootNodeExtras();
        nodes.push_back(document.AddNode(std::move(root)));
        for (size_t frame = 1; frame < model.frames.size(); ++frame) {
            const SourceFrame& source = model.frames[frame];
            gltf::Node node;
            node.name = source.name;
            node.extras = JointNodeExtras(source.hanim.id);
            SetJointTransform(FromRwFrame(source.matrix), node);
            nodes.push_back(document.AddNode(std::move(node)));
            const size_t parent = static_cast<size_t>(source.parent);
            document.nodes[static_cast<size_t>(nodes[parent])].children.push_back(nodes.back());
        }
        document.sceneName = modelName;
        document.sceneNodes = {nodes.front()};
    }

    void AddSkin(const PedSkeletonFrames& skeleton, const std::string& modelName) {
        const formats::Skin& skin = model.geometries[0].skin;
        gltf::Skin result;
        result.name = modelName;
        std::vector<float> inverseBinds;
        for (size_t i = 0; i < skeleton.nodeFrames.size(); ++i) {
            result.joints.push_back(nodes[static_cast<size_t>(skeleton.nodeFrames[i])]);
            const Matrix4 inverse = StoredMatrix(skin.inverseBindMatrices[i]);
            for (double value : inverse.m) {
                inverseBinds.push_back(static_cast<float>(value));
            }
        }
        result.inverseBindMatrices =
            document.AddFloatAccessor(inverseBinds, gltf::AccessorType::Mat4, false);
        document.skins.push_back(std::move(result));
    }

    void AddMeshNode(int mesh, const std::string& modelName) {
        gltf::Node node;
        node.name = modelName + "_mesh";
        node.mesh = mesh;
        node.skin = 0;
        const int index = document.AddNode(std::move(node));
        const size_t frame = static_cast<size_t>(model.atomics[0].frame);
        document.nodes[static_cast<size_t>(nodes[frame])].children.push_back(index);
    }

private:
    const SourceModel& model;
    gltf::Document& document;
    // glTF node of every frame, by frame index.
    std::vector<int> nodes;
};

}

bool ReadPedSkeleton(const SourceModel& model, PedSkeletonFrames& skeleton, std::string& error) {
    if (!CheckAtomic(model, error)) {
        return false;
    }
    std::set<int32_t> frameIds;
    for (size_t frame = 1; frame < model.frames.size(); ++frame) {
        const SourceFrame& source = model.frames[frame];
        if (!source.hasHAnim || StockBoneIndex(source.hanim.id) < 0 ||
            !frameIds.insert(source.hanim.id).second) {
            error = FrameLabel(model, static_cast<int>(frame)) +
                    " has no stock bone ID or repeats one";
            return false;
        }
        if (!source.hanim.nodes.empty()) {
            skeleton.hierarchyFrame = static_cast<int>(frame);
        }
    }
    if (frameIds.size() != kStockBoneCount || skeleton.hierarchyFrame < 0) {
        error = "the skeleton has " + std::to_string(frameIds.size()) +
                " bones; a ped has the stock " + std::to_string(kStockBoneCount);
        return false;
    }
    const std::vector<formats::HAnimNode>& nodes =
        model.frames[static_cast<size_t>(skeleton.hierarchyFrame)].hanim.nodes;
    for (const formats::HAnimNode& node : nodes) {
        for (size_t frame = 1; frame < model.frames.size(); ++frame) {
            if (model.frames[frame].hanim.id == node.id) {
                skeleton.nodeFrames.push_back(static_cast<int>(frame));
            }
        }
    }
    const formats::Skin& skin = model.geometries[0].skin;
    if (skeleton.nodeFrames.size() != kStockBoneCount || nodes.size() != kStockBoneCount ||
        skin.boneCount != kStockBoneCount) {
        error = "the hierarchy has " + std::to_string(nodes.size()) + " nodes and the skin " +
                std::to_string(skin.boneCount) + " bones; both need the stock " +
                std::to_string(kStockBoneCount);
        return false;
    }
    return true;
}

bool BuildPedScene(const SourceModel& model, const std::string& modelName,
                   MaterialBuilder& materials, gltf::Document& document,
                   std::vector<std::string>& notes, std::string& error) {
    PedSkeletonFrames skeleton;
    if (!ReadPedSkeleton(model, skeleton, error)) {
        return false;
    }
    NoteParents(model, notes);
    NoteHierarchy(model, skeleton, notes);
    if (!IsIdentity(FromRwFrame(model.frames[0].matrix), kIdentityTolerance)) {
        notes.push_back("the clump root frame's transform is dropped; the loader's is identity");
    }
    PedSceneBuilder builder(model, document);
    builder.AddNodes(modelName);
    builder.AddSkin(skeleton, modelName);
    SourceGeometry geometry = model.geometries[0];
    const size_t merged = MergeRepeatedBones(geometry.skin);
    if (merged > 0) {
        notes.push_back(std::to_string(merged) +
                        " vertices list a bone twice; its influences are merged, as the engine "
                        "sums them");
    }
    int mesh = -1;
    if (!BuildGeometryMesh(document, materials, geometry, model.atomics[0], modelName, notes, mesh,
                           error)) {
        return false;
    }
    builder.AddMeshNode(mesh, modelName);
    return true;
}

}
