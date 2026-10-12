#include "ped/skin_stream.h"

#include "game/rw_types.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>

namespace ped {
namespace {

// Version word of the HAnim PLG.
constexpr int32_t kHAnimVersion = 0x100;
constexpr size_t kInfluences = 4;
// The RwMatrix flag bits RW defines.
constexpr uint32_t kMatrixFlagBits =
    game::kMatrixTypeNormal | game::kMatrixTypeOrthogonal | game::kMatrixInternalIdentity;

std::string Hex(uint32_t value) {
    char text[16];
    std::snprintf(text, sizeof(text), "0x%X", value);
    return text;
}

template <typename T>
void Append(std::vector<uint8_t>& stream, const T& value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    stream.insert(stream.end(), bytes, bytes + sizeof(T));
}

// An RwMatrix as stored: right, flags, up, pad1, at, pad2, pos, pad3.
void AppendMatrix(std::vector<uint8_t>& stream, const model::Mat4& matrix,
                  const MatrixWords& words) {
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 3; ++row) {
            Append(stream, matrix.m[column * 4 + row]);
        }
        Append(stream, words[static_cast<size_t>(column)]);
    }
}

// The used-bone list usedJoints gives (format.md 6.3): each joint of the skin
// at most once and every bone with a non-zero weight, as RenderWare's own
// lists hold them.
bool ListedUsedBones(const std::vector<int>& usedJoints, const std::vector<uint8_t>& boneOfJoint,
                     const std::set<uint8_t>& weighted, std::vector<uint8_t>& list,
                     std::string& error) {
    std::set<uint8_t> listed;
    list.clear();
    for (const int joint : usedJoints) {
        if (joint < 0 || static_cast<size_t>(joint) >= boneOfJoint.size() ||
            !listed.insert(boneOfJoint[static_cast<size_t>(joint)]).second) {
            error = "usedJoints names joint " + std::to_string(joint) +
                    " outside the skin or twice";
            return false;
        }
        list.push_back(boneOfJoint[static_cast<size_t>(joint)]);
    }
    for (const uint8_t bone : weighted) {
        if (listed.count(bone) == 0) {
            error = "usedJoints leaves out bone " + std::to_string(bone) +
                    ", which has a non-zero weight";
            return false;
        }
    }
    return true;
}

bool CheckWeights(const model::MeshData& mesh, std::string& error) {
    if (mesh.weights.size() != mesh.positions.size()) {
        error = "WEIGHTS_0 does not have one entry per vertex";
        return false;
    }
    for (size_t v = 0; v < mesh.weights.size(); ++v) {
        bool positive = false;
        for (const float weight : mesh.weights[v]) {
            if (!std::isfinite(weight) || weight < 0.0f) {
                error = "vertex " + std::to_string(v) +
                        ": WEIGHTS_0 must be finite and non-negative";
                return false;
            }
            positive = positive || weight > 0.0f;
        }
        if (!positive) {
            error = "vertex " + std::to_string(v) + ": WEIGHTS_0 has no positive bone weight";
            return false;
        }
    }
    return true;
}

}  // namespace

bool CheckHAnimHeader(const HAnimHeader& header, std::string& error) {
    if (header.keyFrameSize != game::kHAnimKeyFrameSize) {
        error = "keyFrameSize " + std::to_string(header.keyFrameSize) +
                ": the engine's HAnim key frames are 36 bytes";
        return false;
    }
    if ((header.flags & ~game::kHAnimHierarchyFlags) != 0) {
        error = "hierarchyFlags " + Hex(header.flags) +
                ": the engine takes only 0x1000, 0x2000 and 0x4000 (0x2 leaves the hierarchy "
                "without bone matrices, 0x1 marks a sub-hierarchy, whose arrays are never "
                "freed)";
        return false;
    }
    return true;
}

std::vector<uint8_t> HAnimStream(int32_t boneId, const std::vector<HAnimNode>& nodes,
                                 const HAnimHeader& header) {
    std::vector<uint8_t> stream;
    Append(stream, kHAnimVersion);
    Append(stream, boneId);
    Append(stream, static_cast<int32_t>(nodes.size()));
    if (!nodes.empty()) {
        Append(stream, header.flags);
        Append(stream, header.keyFrameSize);
        for (size_t i = 0; i < nodes.size(); ++i) {
            Append(stream, nodes[i].boneId);
            Append(stream, static_cast<int32_t>(i));
            Append(stream, nodes[i].flags);
        }
    }
    return stream;
}

bool SkinStream(const model::MeshData& mesh, const std::vector<uint8_t>& boneOfJoint,
                const std::array<model::Mat4, kStockBoneCount>& inverseBinds,
                const std::array<MatrixWords, kStockBoneCount>& words,
                std::vector<uint8_t>& stream, std::string& error) {
    return SkinStream(mesh, boneOfJoint,
                      std::vector<model::Mat4>(inverseBinds.begin(), inverseBinds.end()),
                      std::vector<MatrixWords>(words.begin(), words.end()), stream, error);
}

bool SkinStream(const model::MeshData& mesh, const std::vector<uint8_t>& boneOfJoint,
                const std::vector<model::Mat4>& inverseBinds,
                const std::vector<MatrixWords>& words, std::vector<uint8_t>& stream,
                std::string& error) {
    if (inverseBinds.empty() || inverseBinds.size() > UINT8_MAX) {
        error = "the skin has " + std::to_string(inverseBinds.size()) + " bones";
        return false;
    }
    if (!words.empty() && words.size() != inverseBinds.size()) {
        error = "the skin has " + std::to_string(words.size()) + " matrix word sets for " +
                std::to_string(inverseBinds.size()) + " bones";
        return false;
    }
    for (size_t b = 0; b < words.size(); ++b) {
        if ((words[b][0] & ~kMatrixFlagBits) != 0) {
            error = "inverseBindWords flag word " + Hex(words[b][0]) + " of bone " +
                    std::to_string(b) + ": RwMatrix flags hold only 0x1, 0x2 and 0x20000";
            return false;
        }
    }
    if (mesh.joints.size() != mesh.positions.size()) {
        error = "the skinned mesh has no JOINTS_0 and WEIGHTS_0";
        return false;
    }
    if (!CheckWeights(mesh, error)) {
        return false;
    }
    std::vector<uint8_t> indices;
    std::set<uint8_t> used;
    size_t maxWeights = 0;
    for (size_t v = 0; v < mesh.joints.size(); ++v) {
        size_t influences = 0;
        for (size_t i = 0; i < kInfluences; ++i) {
            const uint8_t joint = mesh.joints[v][i];
            if (joint >= boneOfJoint.size()) {
                error = "JOINTS_0 names joint " + std::to_string(joint) + " outside the skin";
                return false;
            }
            indices.push_back(boneOfJoint[joint]);
            if (mesh.weights[v][i] != 0.0f) {
                used.insert(boneOfJoint[joint]);
                ++influences;
            }
        }
        maxWeights = std::max(maxWeights, influences);
    }
    std::vector<uint8_t> usedList(used.begin(), used.end());
    if (!mesh.usedJoints.empty() &&
        !ListedUsedBones(mesh.usedJoints, boneOfJoint, used, usedList, error)) {
        return false;
    }
    stream.clear();
    Append(stream, static_cast<uint8_t>(inverseBinds.size()));
    Append(stream, static_cast<uint8_t>(usedList.size()));
    Append(stream, static_cast<uint8_t>(maxWeights));
    Append(stream, uint8_t{0});
    stream.insert(stream.end(), usedList.begin(), usedList.end());
    stream.insert(stream.end(), indices.begin(), indices.end());
    for (const std::array<float, 4>& weights : mesh.weights) {
        for (float weight : weights) {
            Append(stream, weight);
        }
    }
    for (size_t b = 0; b < inverseBinds.size(); ++b) {
        AppendMatrix(stream, inverseBinds[b], words.empty() ? MatrixWords{} : words[b]);
    }
    // Bone limit, mesh count and run-length count of the split data.
    for (int i = 0; i < 3; ++i) {
        Append(stream, int32_t{0});
    }
    return true;
}

}  // namespace ped
