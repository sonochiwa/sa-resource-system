#include "ped/skin_stream.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace ped {
namespace {

// Version word of the HAnim PLG and rpHANIMSTDKEYFRAMESIZE.
constexpr int32_t kHAnimVersion = 0x100;
constexpr int32_t kStandardKeyFrameSize = 36;
constexpr size_t kInfluences = 4;

template <typename T>
void Append(std::vector<uint8_t>& stream, const T& value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    stream.insert(stream.end(), bytes, bytes + sizeof(T));
}

// An RwMatrix as stored: right, flags, up, pad, at, pad, pos, pad; the flag
// and pad words are 0 (vanilla pads hold leftover bytes the engine never reads).
void AppendMatrix(std::vector<uint8_t>& stream, const model::Mat4& matrix) {
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 3; ++row) {
            Append(stream, matrix.m[column * 4 + row]);
        }
        Append(stream, uint32_t{0});
    }
}

}  // namespace

std::vector<uint8_t> HAnimStream(int32_t boneId, const std::vector<HAnimNode>& nodes) {
    std::vector<uint8_t> stream;
    Append(stream, kHAnimVersion);
    Append(stream, boneId);
    Append(stream, static_cast<int32_t>(nodes.size()));
    if (!nodes.empty()) {
        Append(stream, uint32_t{0});
        Append(stream, kStandardKeyFrameSize);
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
                std::vector<uint8_t>& stream, std::string& error) {
    return SkinStream(mesh, boneOfJoint,
                      std::vector<model::Mat4>(inverseBinds.begin(), inverseBinds.end()), stream,
                      error);
}

bool SkinStream(const model::MeshData& mesh, const std::vector<uint8_t>& boneOfJoint,
                const std::vector<model::Mat4>& inverseBinds, std::vector<uint8_t>& stream,
                std::string& error) {
    if (inverseBinds.empty() || inverseBinds.size() > UINT8_MAX) {
        error = "the skin has " + std::to_string(inverseBinds.size()) + " bones";
        return false;
    }
    if (mesh.joints.size() != mesh.positions.size()) {
        error = "the skinned mesh has no JOINTS_0 and WEIGHTS_0";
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
    stream.clear();
    Append(stream, static_cast<uint8_t>(inverseBinds.size()));
    Append(stream, static_cast<uint8_t>(used.size()));
    Append(stream, static_cast<uint8_t>(maxWeights));
    Append(stream, uint8_t{0});
    stream.insert(stream.end(), used.begin(), used.end());
    stream.insert(stream.end(), indices.begin(), indices.end());
    for (const std::array<float, 4>& weights : mesh.weights) {
        for (float weight : weights) {
            Append(stream, weight);
        }
    }
    for (const model::Mat4& matrix : inverseBinds) {
        AppendMatrix(stream, matrix);
    }
    // Bone limit, mesh count and run-length count of the split data.
    for (int i = 0; i < 3; ++i) {
        Append(stream, int32_t{0});
    }
    return true;
}

}  // namespace ped
