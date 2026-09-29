#pragma once

#include "converter/convert/anim_keys.h"
#include "converter/convert/anim_skeleton.h"
#include "converter/formats/ifp.h"
#include "converter/gltf/gltf_document.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace convert {

// Builds the glTF document of one animation library. The scene is a root
// node holding the stock ped skeleton in its rest pose and one node for each
// other bone the clips animate: bones with an ID outside the stock skeleton
// carry that ID, bones the IFP binds by name carry only the name. Every one
// of these nodes is a joint of a skin that no mesh uses, so tools import the
// library as one armature with one action per clip.
class AnimationDocumentBuilder {
public:
    // floatKeys: the vanilla file is an ANPK package, whose floats the game
    // cuts to 16 bits on load.
    AnimationDocumentBuilder(const PedSkeleton& skeleton, const std::string& name, bool floatKeys,
                             gltf::Document& document);

    // Adds a glTF animation named like the clip. Returns the number of channels.
    size_t AddClip(const formats::IfpClip& clip, bool anpk, KeyAdjustments& adjustments,
                   std::vector<std::string>& notes);
    // Adds the skin; call after the last clip.
    void Finish();

    size_t ExtraBoneNodes() const { return byBoneId.size(); }
    size_t NamedNodes() const { return byName.size(); }
    // Rest transforms the joints could not hold (JointTransformNote).
    const std::vector<std::string>& SkeletonNotes() const { return skeletonNotes; }

private:
    void AddSkeleton(const PedSkeleton& skeleton);
    int NodeFor(const formats::IfpSequence& sequence);
    int AddJoint(gltf::Node node, int parent, const Matrix4& local);
    int AddSampler(gltf::Animation& animation, int input, const std::vector<float>& values,
                   gltf::AccessorType type);

    gltf::Document& target;
    int root = -1;
    // glTF-axes rest transform of every node relative to its parent, by node index.
    std::vector<Matrix4> locals;
    std::vector<int> parents;
    std::vector<int> joints;
    std::map<int32_t, int> stockBones;
    std::map<int32_t, int> byBoneId;
    std::map<std::string, int> byName;
    std::vector<std::string> skeletonNotes;
};

}
