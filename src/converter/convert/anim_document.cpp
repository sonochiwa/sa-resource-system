#include "converter/convert/anim_document.h"

#include "converter/ascii_text.h"
#include "converter/json_writer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace convert {

namespace {

constexpr int kFormatVersion = 1;
// ANP3 clip flag of clips stored in the 16-bit frame types.
constexpr uint32_t kClipCompressed = 1;

std::string RootExtras() {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    json.StringField("role", "root");
    json.IntField("formatVersion", kFormatVersion);
    json.EndObject();
    json.EndObject();
    return json.Text();
}

// The engine's stored time of a sequence's first key, which the glTF times
// count from: the clip lasts until the latest stored key time.
std::string StartExtras(float start) {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    json.FloatField("start", start);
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

std::string BoneExtras(int32_t boneId) {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    json.IntField("boneId", boneId);
    json.EndObject();
    json.EndObject();
    return json.Text();
}

Matrix4 ComposeTrs(const gltf::Node& node) {
    const double x = node.rotation[0], y = node.rotation[1], z = node.rotation[2];
    const double w = node.rotation[3];
    const double rotation[3][3] = {
        {1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
        {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
        {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}};
    Matrix4 result;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            result.At(row, column) =
                rotation[row][column] * node.scale[static_cast<size_t>(column)];
        }
        result.At(row, 3) = node.translation[static_cast<size_t>(row)];
    }
    return result;
}

// Gram-Schmidt on the axes, keeping the position. Rest frames of the vanilla
// skeleton are rotations with float noise; an animated glTF node must use
// translation, rotation and scale rather than a matrix.
Matrix4 Orthonormalised(const Matrix4& matrix) {
    double axes[3][3];
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            axes[column][row] = matrix.At(row, column);
        }
    }
    const auto normalise = [](double* v) {
        const double length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        for (int i = 0; i < 3; ++i) {
            v[i] /= length;
        }
    };
    normalise(axes[0]);
    const double dot = axes[0][0] * axes[1][0] + axes[0][1] * axes[1][1] + axes[0][2] * axes[1][2];
    for (int i = 0; i < 3; ++i) {
        axes[1][i] -= dot * axes[0][i];
    }
    normalise(axes[1]);
    axes[2][0] = axes[0][1] * axes[1][2] - axes[0][2] * axes[1][1];
    axes[2][1] = axes[0][2] * axes[1][0] - axes[0][0] * axes[1][2];
    axes[2][2] = axes[0][0] * axes[1][1] - axes[0][1] * axes[1][0];
    Matrix4 result = matrix;
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            result.At(row, column) = axes[column][row];
        }
    }
    return result;
}

// Sets the node's rest transform from a GTA-axes local matrix and returns the
// glTF-axes matrix the node now holds.
Matrix4 SetRestTransform(const Matrix4& gtaLocal, gltf::Node& node) {
    SetNodeTransform(GtaToGltf(gtaLocal), node);
    if (node.hasMatrix) {
        node.hasMatrix = false;
        SetNodeTransform(Orthonormalised(GtaToGltf(gtaLocal)), node);
    }
    return ComposeTrs(node);
}

}

AnimationDocumentBuilder::AnimationDocumentBuilder(const PedSkeleton& skeleton,
                                                   const std::string& name,
                                                   gltf::Document& document)
    : target(document) {
    gltf::Node node;
    node.name = name;
    node.extras = RootExtras();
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
        node.extras = BoneExtras(bone.boneId);
        const Matrix4 local = SetRestTransform(bone.local, node);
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
        node.extras = BoneExtras(sequence.boneTag);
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
    std::vector<int> nodes;
    for (const formats::IfpSequence& sequence : clip.sequences) {
        nodes.push_back(NodeFor(sequence));
    }
    for (size_t i = 0; i < clip.sequences.size(); ++i) {
        const formats::IfpSequence& sequence = clip.sequences[i];
        const int node = nodes[i];
        // The engine binds sequences in order and a later one for the same
        // frame replaces the earlier, so only the last one ever plays.
        if (std::find(nodes.begin() + static_cast<std::ptrdiff_t>(i) + 1, nodes.end(), node) !=
            nodes.end()) {
            notes.push_back(clip.name + ": sequence " + sequence.name +
                            " dropped; a later one animates the same bone");
            continue;
        }
        const AnimationKeys keys = ConvertKeys(sequence, anpk, adjustments);
        if (keys.times.empty()) {
            notes.push_back(clip.name + ": sequence " + sequence.name +
                            " has no playable key and is dropped");
            continue;
        }
        const int input = target.AddFloatAccessor(keys.times, gltf::AccessorType::Scalar, false);
        // Sampler inputs must carry bounds; the times increase strictly.
        gltf::Accessor& times = target.accessors[static_cast<size_t>(input)];
        times.hasBounds = true;
        times.min[0] = keys.times.front();
        times.max[0] = keys.times.back();
        const auto addChannel = [&](const std::vector<float>& values, gltf::AccessorType type,
                                    gltf::AnimationPath path) {
            gltf::AnimationChannel channel;
            channel.sampler = AddSampler(animation, input, values, type);
            channel.node = node;
            channel.path = path;
            if (keys.start != 0.0f) {
                animation.samplers[static_cast<size_t>(channel.sampler)].extras =
                    StartExtras(keys.start);
            }
            animation.channels.push_back(channel);
        };
        addChannel(keys.rotations, gltf::AccessorType::Vec4, gltf::AnimationPath::Rotation);
        if (!keys.translations.empty()) {
            addChannel(keys.translations, gltf::AccessorType::Vec3,
                       gltf::AnimationPath::Translation);
        }
        if (!keys.scales.empty()) {
            addChannel(keys.scales, gltf::AccessorType::Vec3, gltf::AnimationPath::Scale);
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
