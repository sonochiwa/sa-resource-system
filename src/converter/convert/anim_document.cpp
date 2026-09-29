#include "converter/convert/anim_document.h"

#include "converter/ascii_text.h"
#include "converter/convert/skeleton_extras.h"
#include "converter/json_writer.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <utility>

namespace convert {

namespace {

// ANP3 clip flag of clips stored in the 16-bit frame types.
constexpr uint32_t kClipCompressed = 1;

// A stored float: a number, or the bits of one a JSON number cannot carry
// exactly (anim::ReadStoredFloat).
void StoredFloat(JsonWriter& json, float value) {
    if (value == 0.0f || std::isnormal(value)) {
        json.Float(value);
        return;
    }
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    char text[16];
    std::snprintf(text, sizeof(text), "0x%08X", bits);
    json.String(text);
}

void StoredList(JsonWriter& json, const char* key, const std::vector<StoredKey>& list,
                size_t components) {
    if (list.empty()) {
        return;
    }
    json.BeginArrayField(key);
    for (const StoredKey& stored : list) {
        json.BeginArray();
        json.UInt(stored.index);
        for (size_t c = 0; c < components; ++c) {
            StoredFloat(json, stored.values[c]);
        }
        json.EndArray();
    }
    json.EndArray();
}

// The sampler extras of a channel: the stored time of the sequence's first
// key, which the input times count from, and the keys whose stored time or
// value the glTF data does not give back.
std::string SamplerExtras(const AnimationKeys& keys, const std::vector<StoredKey>& values,
                          size_t components) {
    if (keys.start == 0.0f && keys.storedTimes.empty() && values.empty()) {
        return {};
    }
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    if (keys.start != 0.0f) {
        json.FloatField("start", keys.start);
    }
    StoredList(json, "storedTimes", keys.storedTimes, 1);
    StoredList(json, "storedValues", values, components);
    json.EndObject();
    json.EndObject();
    return json.Text();
}

// ANP3 clips the game keeps in float frames instead of the 16-bit ones.
std::string UncompressedExtras() {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    json.BoolField("compressed", false);
    json.EndObject();
    json.EndObject();
    return json.Text();
}

}

AnimationDocumentBuilder::AnimationDocumentBuilder(const PedSkeleton& skeleton,
                                                   const std::string& name, bool floatKeys,
                                                   gltf::Document& document)
    : target(document) {
    gltf::Node node;
    node.name = name;
    node.extras = floatKeys ? FloatKeysRootExtras() : RootNodeExtras();
    root = target.AddNode(std::move(node));
    locals.push_back(Matrix4{});
    parents.push_back(-1);
    target.sceneName = name;
    target.sceneNodes.push_back(root);
    AddSkeleton(skeleton);
}

void AnimationDocumentBuilder::AddSkeleton(const PedSkeleton& skeleton) {
    std::vector<int> nodes;
    for (const SkeletonBone& bone : skeleton.bones) {
        gltf::Node node;
        node.name = bone.name;
        node.extras = JointNodeExtras(bone.boneId);
        if (!SetJointTransform(bone.local, node)) {
            skeletonNotes.push_back(JointTransformNote(bone.name));
        }
        const Matrix4 local = NodeMatrix(node);
        const int parent = bone.parent >= 0 ? nodes[static_cast<size_t>(bone.parent)] : root;
        nodes.push_back(AddJoint(std::move(node), parent, local));
        stockBones.emplace(bone.boneId, nodes.back());
    }
}

int AnimationDocumentBuilder::AddJoint(gltf::Node node, int parent, const Matrix4& local) {
    const int index = target.AddNode(std::move(node));
    target.nodes[static_cast<size_t>(parent)].children.push_back(index);
    locals.push_back(local);
    parents.push_back(parent);
    joints.push_back(index);
    return index;
}

int AnimationDocumentBuilder::NodeFor(const formats::IfpSequence& sequence) {
    if (sequence.boneTag != -1) {
        const auto stock = stockBones.find(sequence.boneTag);
        if (stock != stockBones.end()) {
            return stock->second;
        }
        const auto found = byBoneId.find(sequence.boneTag);
        if (found != byBoneId.end()) {
            return found->second;
        }
    } else {
        const auto found = byName.find(ToLowerAscii(sequence.name));
        if (found != byName.end()) {
            return found->second;
        }
    }
    // A bone outside the stock skeleton has no known parent or rest pose; it
    // hangs below the root at the origin, and its keys are local values of
    // whatever frame the engine binds them to.
    gltf::Node node;
    node.name = sequence.name;
    if (sequence.boneTag != -1) {
        node.extras = JointNodeExtras(sequence.boneTag);
    }
    const int index = AddJoint(std::move(node), root, Matrix4{});
    if (sequence.boneTag != -1) {
        byBoneId.emplace(sequence.boneTag, index);
    } else {
        byName.emplace(ToLowerAscii(sequence.name), index);
    }
    return index;
}

int AnimationDocumentBuilder::AddSampler(gltf::Animation& animation, int input,
                                         const std::vector<float>& values,
                                         gltf::AccessorType type) {
    gltf::AnimationSampler sampler;
    sampler.input = input;
    sampler.output = target.AddFloatAccessor(values, type, false);
    animation.samplers.push_back(sampler);
    return static_cast<int>(animation.samplers.size() - 1);
}

size_t AnimationDocumentBuilder::AddClip(const formats::IfpClip& clip, bool anpk,
                                         KeyAdjustments& adjustments,
                                         std::vector<std::string>& notes) {
    gltf::Animation animation;
    animation.name = clip.name;
    if (!anpk && (clip.flags & kClipCompressed) == 0) {
        animation.extras = UncompressedExtras();
    }
    for (size_t i = 0; i < clip.sequences.size(); ++i) {
        const formats::IfpSequence& sequence = clip.sequences[i];
        // One node carries one channel per path, and the engine plays only
        // the later sequence for a frame.
        if (formats::IsSuperseded(clip, i)) {
            ++adjustments.supersededSequences;
            notes.push_back(clip.name + ": sequence " + sequence.name +
                            " dropped; a later one animates the same bone");
            continue;
        }
        const int node = NodeFor(sequence);
        const AnimationKeys keys = ConvertKeys(sequence, anpk, adjustments);
        if (keys.times.empty()) {
            notes.push_back(clip.name + ": sequence " + sequence.name +
                            " has no keys and is dropped");
            continue;
        }
        const int input = target.AddFloatAccessor(keys.times, gltf::AccessorType::Scalar, false);
        // Sampler inputs must carry bounds; the times increase strictly.
        gltf::Accessor& times = target.accessors[static_cast<size_t>(input)];
        times.hasBounds = true;
        times.min[0] = keys.times.front();
        times.max[0] = keys.times.back();
        const auto addChannel = [&](const std::vector<float>& values, gltf::AccessorType type,
                                    gltf::AnimationPath path, const std::vector<StoredKey>& stored,
                                    size_t components) {
            gltf::AnimationChannel channel;
            channel.sampler = AddSampler(animation, input, values, type);
            channel.node = node;
            channel.path = path;
            animation.samplers[static_cast<size_t>(channel.sampler)].extras =
                SamplerExtras(keys, stored, components);
            animation.channels.push_back(channel);
        };
        addChannel(keys.rotations, gltf::AccessorType::Vec4, gltf::AnimationPath::Rotation,
                   keys.storedRotations, 4);
        if (sequence.hasTranslation) {
            addChannel(keys.translations, gltf::AccessorType::Vec3,
                       gltf::AnimationPath::Translation, keys.storedTranslations, 3);
        }
    }
    if (animation.channels.empty()) {
        notes.push_back(clip.name + ": no sequence with keys, clip dropped");
        return 0;
    }
    const size_t channels = animation.channels.size();
    target.animations.push_back(std::move(animation));
    return channels;
}

void AnimationDocumentBuilder::Finish() {
    std::vector<float> inverseBinds;
    for (int joint : joints) {
        Matrix4 world;
        for (int node = joint; node >= 0; node = parents[static_cast<size_t>(node)]) {
            world = Multiply(locals[static_cast<size_t>(node)], world);
        }
        const Matrix4 inverse = InverseAffine(world);
        for (double value : inverse.m) {
            inverseBinds.push_back(static_cast<float>(value));
        }
    }
    gltf::Skin skin;
    skin.name = target.sceneName;
    skin.joints = joints;
    skin.inverseBindMatrices =
        target.AddFloatAccessor(inverseBinds, gltf::AccessorType::Mat4, false);
    target.skins.push_back(std::move(skin));
}

}
