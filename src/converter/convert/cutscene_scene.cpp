#include "converter/convert/cutscene_scene.h"

#include "converter/convert/mesh_builder.h"
#include "converter/convert/skeleton_extras.h"
#include "converter/convert/skin_data.h"
#include "converter/convert/transform.h"
#include "converter/json_writer.h"

#include <map>

namespace convert {

namespace {

constexpr double kIdentityTolerance = 1e-6;

std::string FrameLabel(const SourceModel& model, size_t frame) {
    return "frame " + std::to_string(frame) + " '" + model.frames[frame].name + "'";
}

// extras of a frame without a bone: an empty gtasa object keeps it a frame
// (format.md 3.3).
std::string PlainFrameExtras() {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    json.EndObject();
    json.EndObject();
    return json.Text();
}

bool FindHierarchy(const SourceModel& model, ClumpSkeleton& skeleton, std::string& error) {
    for (size_t frame = 0; frame < model.frames.size(); ++frame) {
        if (!model.frames[frame].hasHAnim || model.frames[frame].hanim.nodes.empty()) {
            continue;
        }
        if (skeleton.hierarchyFrame >= 0) {
            error = FrameLabel(model, frame) + " carries a second HAnim hierarchy";
            return false;
        }
        skeleton.hierarchyFrame = static_cast<int>(frame);
    }
    if (skeleton.hierarchyFrame < 0) {
        return true;
    }
    const std::vector<formats::HAnimNode>& nodes =
        model.frames[static_cast<size_t>(skeleton.hierarchyFrame)].hanim.nodes;
    for (const formats::HAnimNode& node : nodes) {
        int found = -1;
        for (size_t frame = 1; frame < model.frames.size(); ++frame) {
            const SourceFrame& source = model.frames[frame];
            if (source.hasHAnim && source.hanim.id == node.id) {
                if (found >= 0) {
                    error = "bone " + std::to_string(node.id) + " sits on two frames";
                    return false;
                }
                found = static_cast<int>(frame);
            }
        }
        if (found < 0) {
            error = "hierarchy node " + std::to_string(node.id) + " has no frame";
            return false;
        }
        skeleton.nodeFrames.push_back(found);
    }
    if (skeleton.nodeFrames.front() != skeleton.hierarchyFrame) {
        error = "the hierarchy sits on " + FrameLabel(model, static_cast<size_t>(
                                                                 skeleton.hierarchyFrame)) +
                ", not on the frame of its first node";
        return false;
    }
    return true;
}

// Every numbered frame is a hierarchy node, so the loader can derive the
// frames' HAnim data from the skin's joints alone.
bool CheckBoneFrames(const SourceModel& model, const ClumpSkeleton& skeleton,
                     std::string& error) {
    for (size_t frame = 1; frame < model.frames.size(); ++frame) {
        if (!model.frames[frame].hasHAnim) {
            continue;
        }
        bool inHierarchy = false;
        for (int node : skeleton.nodeFrames) {
            inHierarchy = inHierarchy || node == static_cast<int>(frame);
        }
        if (!inHierarchy) {
            error = FrameLabel(model, frame) + " has HAnim data outside the hierarchy";
            return false;
        }
    }
    return true;
}

bool CheckSkin(const SourceModel& model, const ClumpSkeleton& skeleton, std::string& error) {
    size_t skinned = 0;
    for (const SourceGeometry& geometry : model.geometries) {
        if (!geometry.hasSkin) {
            continue;
        }
        ++skinned;
        if (geometry.skin.boneCount != skeleton.nodeFrames.size() ||
            geometry.skin.inverseBindMatrices.size() != skeleton.nodeFrames.size()) {
            error = "the skin has " + std::to_string(geometry.skin.boneCount) +
                    " bones and the hierarchy " + std::to_string(skeleton.nodeFrames.size()) +
                    " nodes";
            return false;
        }
    }
    if (skinned > 1) {
        error = std::to_string(skinned) + " skinned geometries; a clump has at most one";
        return false;
    }
    return true;
}

class ClumpSceneBuilder {
public:
    ClumpSceneBuilder(const SourceModel& source, gltf::Document& target,
                      std::vector<std::string>& conversionNotes)
        : model(source), document(target), notes(conversionNotes) {}

    void AddNodes(const std::string& modelName) {
        gltf::Node root;
        root.name = modelName;
        root.extras = RootNodeExtras();
        nodes.push_back(document.AddNode(std::move(root)));
        if (!model.frames[0].name.empty()) {
            notes.push_back("the clump root frame's name '" + model.frames[0].name +
                            "' is dropped; the loader leaves it unnamed");
        }
        if (!IsIdentity(FromRwFrame(model.frames[0].matrix), kIdentityTolerance)) {
            notes.push_back("the clump root frame's transform is dropped; the loader's is "
                            "identity");
        }
        for (size_t frame = 1; frame < model.frames.size(); ++frame) {
            const SourceFrame& source = model.frames[frame];
            gltf::Node node;
            node.name = source.name;
            node.extras = source.hasHAnim ? JointNodeExtras(source.hanim.id) : PlainFrameExtras();
            const Matrix4 local = FromRwFrame(source.matrix);
            SetJointTransform(local, node);
            if (MaxDifference(RigidPart(local), local) > kIdentityTolerance) {
                notes.push_back(FrameLabel(model, frame) +
                                ": scale or shear of the frame matrix is dropped");
            }
            nodes.push_back(document.AddNode(std::move(node)));
            const size_t parent = static_cast<size_t>(source.parent);
            document.nodes[static_cast<size_t>(nodes[parent])].children.push_back(nodes.back());
        }
        document.sceneName = modelName;
        document.sceneNodes = {nodes.front()};
    }

    void AddSkin(const ClumpSkeleton& skeleton, const std::string& modelName) {
        if (skeleton.nodeFrames.empty()) {
            return;
        }
        gltf::Skin skin;
        skin.name = modelName;
        for (int frame : skeleton.nodeFrames) {
            skin.joints.push_back(nodes[static_cast<size_t>(frame)]);
        }
        for (const SourceGeometry& geometry : model.geometries) {
            if (!geometry.hasSkin) {
                continue;
            }
            std::vector<float> inverseBinds;
            for (const std::array<uint32_t, 16>& words : geometry.skin.inverseBindMatrices) {
                for (double value : StoredMatrix(words).m) {
                    inverseBinds.push_back(static_cast<float>(value));
                }
            }
            skin.inverseBindMatrices =
                document.AddFloatAccessor(inverseBinds, gltf::AccessorType::Mat4, false);
        }
        document.skins.push_back(std::move(skin));
    }

    bool AddAtomics(MaterialBuilder& materials, const std::string& modelName,
                    std::string& error) {
        std::map<std::string, int> uses;
        for (const SourceAtomic& atomic : model.atomics) {
            SourceGeometry geometry = model.geometries[static_cast<size_t>(atomic.geometry)];
            const std::string& frameName = model.frames[static_cast<size_t>(atomic.frame)].name;
            std::string name = (frameName.empty() ? modelName : frameName) + "_mesh";
            const int use = uses[name]++;
            name += use > 0 ? std::to_string(use) : std::string();
            if (geometry.hasSkin) {
                const size_t merged = MergeRepeatedBones(geometry.skin);
                if (merged > 0) {
                    notes.push_back(std::to_string(merged) +
                                    " vertices list a bone twice; its influences are merged, as "
                                    "the engine sums them");
                }
            }
            int mesh = -1;
            if (!BuildGeometryMesh(document, materials, geometry, atomic, name, notes, mesh,
                                   error)) {
                return false;
            }
            gltf::Node node;
            node.name = name;
            node.mesh = mesh;
            node.skin = geometry.hasSkin ? 0 : -1;
            const int index = document.AddNode(std::move(node));
            const size_t frame = static_cast<size_t>(atomic.frame);
            document.nodes[static_cast<size_t>(nodes[frame])].children.push_back(index);
        }
        return true;
    }

private:
    const SourceModel& model;
    gltf::Document& document;
    std::vector<std::string>& notes;
    // glTF node of every frame, by frame index.
    std::vector<int> nodes;
};

}

bool ReadClumpSkeleton(const SourceModel& model, ClumpSkeleton& skeleton, std::string& error) {
    if (model.frames.empty() || model.frames[0].parent != -1 || model.frames[0].hasHAnim) {
        error = "frame 0 is not a clump root without HAnim data";
        return false;
    }
    for (const SourceAtomic& atomic : model.atomics) {
        if (atomic.frame < 0 || atomic.frame >= static_cast<int>(model.frames.size()) ||
            atomic.geometry < 0 || atomic.geometry >= static_cast<int>(model.geometries.size())) {
            error = "an atomic names a missing frame or geometry";
            return false;
        }
    }
    return FindHierarchy(model, skeleton, error) && CheckBoneFrames(model, skeleton, error) &&
           CheckSkin(model, skeleton, error);
}

bool BuildClumpScene(const SourceModel& model, const std::string& modelName,
                     MaterialBuilder& materials, gltf::Document& document,
                     std::vector<std::string>& notes, std::string& error) {
    ClumpSkeleton skeleton;
    if (!ReadClumpSkeleton(model, skeleton, error)) {
        return false;
    }
    if (skeleton.hierarchyFrame >= 0) {
        NoteHierarchy(model, skeleton.hierarchyFrame, skeleton.nodeFrames, notes);
    }
    ClumpSceneBuilder builder(model, document, notes);
    builder.AddNodes(modelName);
    builder.AddSkin(skeleton, modelName);
    return builder.AddAtomics(materials, modelName, error);
}

}
