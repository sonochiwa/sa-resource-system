#include "converter/convert/skin_data.h"

#include <algorithm>

namespace convert {

uint32_t DerivedNodeFlags(const std::vector<int>& parents, size_t node) {
    uint32_t flags = 0;
    for (size_t other = node + 1; other < parents.size(); ++other) {
        flags |= parents[other] == parents[node] ? formats::kHAnimPush : 0;
    }
    const bool leaf = std::find(parents.begin(), parents.end(), static_cast<int>(node)) ==
                      parents.end();
    return flags | (leaf ? formats::kHAnimPop : 0);
}

void NoteHierarchy(const SourceModel& model, int hierarchyFrame,
                   const std::vector<int>& nodeFrames, std::vector<std::string>& notes) {
    const formats::HAnimFrame& hanim = model.frames[static_cast<size_t>(hierarchyFrame)].hanim;
    std::vector<int> parents;
    for (int frame : nodeFrames) {
        int parent = -1;
        for (int ancestor = model.frames[static_cast<size_t>(frame)].parent;
             ancestor >= 0 && parent < 0;
             ancestor = model.frames[static_cast<size_t>(ancestor)].parent) {
            const auto found = std::find(nodeFrames.begin(), nodeFrames.end(), ancestor);
            parent = found == nodeFrames.end() ? -1 : static_cast<int>(found - nodeFrames.begin());
        }
        parents.push_back(parent);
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

JointData NodeJointData(const SourceModel& model, const formats::Skin* skin, int hierarchyFrame,
                        const std::vector<int>& nodeFrames, size_t node) {
    JointData data;
    if (skin != nullptr && node < skin->inverseBindMatrices.size()) {
        const std::array<uint32_t, 16>& words = skin->inverseBindMatrices[node];
        data.inverseBindWords = {words[3], words[7], words[11], words[15]};
    }
    if (nodeFrames[node] == hierarchyFrame) {
        const formats::HAnimFrame& hanim = model.frames[static_cast<size_t>(hierarchyFrame)].hanim;
        data.hierarchyFlags = hanim.hierarchyFlags;
        data.keyFrameSize = hanim.keyFrameSize;
    }
    return data;
}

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

}
