#include "converter/convert/clothes_model.h"

#include "converter/ascii_text.h"

#include <algorithm>
#include <set>

namespace convert {

namespace {

constexpr uint32_t kClumpChunk = 0x10;
constexpr size_t kChunkHeader = 12;
uint32_t ReadWord(const std::vector<uint8_t>& bytes, size_t offset) {
    return static_cast<uint32_t>(bytes[offset]) | static_cast<uint32_t>(bytes[offset + 1]) << 8 |
           static_cast<uint32_t>(bytes[offset + 2]) << 16 |
           static_cast<uint32_t>(bytes[offset + 3]) << 24;
}

// The clump chunks at the top level of the file; the sector padding of the
// IMG entry after them is skipped.
bool SplitClumps(const std::vector<uint8_t>& dff, std::vector<std::vector<uint8_t>>& clumps,
                 std::string& error) {
    size_t offset = 0;
    while (offset + kChunkHeader <= dff.size() && ReadWord(dff, offset) == kClumpChunk) {
        const size_t size = ReadWord(dff, offset + 4);
        if (size > dff.size() - offset - kChunkHeader) {
            error = "clump " + std::to_string(clumps.size()) + " runs past the end of the file";
            return false;
        }
        const auto begin = dff.begin() + static_cast<std::ptrdiff_t>(offset);
        clumps.emplace_back(begin, begin + static_cast<std::ptrdiff_t>(kChunkHeader + size));
        offset += kChunkHeader + size;
    }
    return true;
}

std::string AtomicFrameName(const SourceModel& model) {
    if (model.atomics.size() != 1 || model.atomics[0].frame < 0 ||
        static_cast<size_t>(model.atomics[0].frame) >= model.frames.size()) {
        return std::string();
    }
    return ToLowerAscii(model.frames[static_cast<size_t>(model.atomics[0].frame)].name);
}

}

bool LoadClothesModel(LibrwSession& session, const std::vector<uint8_t>& dff,
                      ClothesModel& model, std::string& error) {
    std::vector<std::vector<uint8_t>> clumps;
    if (!SplitClumps(dff, clumps, error)) {
        return false;
    }
    if (clumps.size() != kShapeCount) {
        error = std::to_string(clumps.size()) + " clumps; a clothes DFF has three";
        return false;
    }
    std::array<bool, kShapeCount> found{};
    for (std::vector<uint8_t>& bytes : clumps) {
        SourceModel clump;
        if (!LoadSourceModel(session, bytes, clump, error)) {
            return false;
        }
        const std::string name = AtomicFrameName(clump);
        size_t shape = 0;
        while (shape < kShapeCount && name != kBodyShapeNames[shape]) {
            ++shape;
        }
        if (shape == kShapeCount || found[shape] || clump.geometries.size() != 1) {
            error = "a clump's atomic frame is '" + name +
                    "'; the three clumps need one atomic each on frames named normal, fat and "
                    "ripped";
            return false;
        }
        found[shape] = true;
        model.shapes[shape] = std::move(clump);
    }
    return true;
}

bool ReadClothesSkeleton(const SourceModel& model, ClothesSkeleton& skeleton, std::string& error) {
    if (model.frames.empty() || model.frames[0].parent != -1 ||
        (model.frames[0].hasHAnim && model.frames[0].hanim.id != -1)) {
        error = "frame 0 is not an unnumbered clump root";
        return false;
    }
    std::set<int32_t> ids;
    for (size_t frame = 1; frame < model.frames.size(); ++frame) {
        const SourceFrame& source = model.frames[frame];
        if (!source.hasHAnim || source.hanim.id < 0 || !ids.insert(source.hanim.id).second) {
            error = "frame " + std::to_string(frame) + " '" + source.name +
                    "' has no bone ID or repeats one";
            return false;
        }
        if (!source.hanim.nodes.empty()) {
            skeleton.hierarchyFrame = static_cast<int>(frame);
        }
    }
    if (skeleton.hierarchyFrame < 0 || model.atomics.empty() ||
        model.atomics[0].frame != skeleton.hierarchyFrame) {
        error = "the atomic does not hang on the frame that carries the HAnim hierarchy";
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
    if (skeleton.nodeFrames.size() != nodes.size() || nodes.size() + 1 != model.frames.size() ||
        skin.boneCount != nodes.size() || skin.inverseBindMatrices.size() != nodes.size()) {
        error = "the hierarchy has " + std::to_string(nodes.size()) + " nodes, the clump " +
                std::to_string(model.frames.size() - 1) + " bone frames and the skin " +
                std::to_string(skin.boneCount) + " bones; they must match";
        return false;
    }
    if (skeleton.nodeFrames[0] != skeleton.hierarchyFrame) {
        error = "the hierarchy's first node is not the frame that carries it";
        return false;
    }
    return true;
}

uint32_t DerivedNodeFlags(const std::vector<int>& parents, size_t node) {
    uint32_t flags = 0;
    for (size_t other = node + 1; other < parents.size(); ++other) {
        flags |= parents[other] == parents[node] ? formats::kHAnimPush : 0;
    }
    const bool leaf = std::find(parents.begin(), parents.end(), static_cast<int>(node)) ==
                      parents.end();
    return flags | (leaf ? formats::kHAnimPop : 0);
}

std::vector<int> NodeParents(const SourceModel& model, const ClothesSkeleton& skeleton) {
    std::vector<int> parents;
    for (int frame : skeleton.nodeFrames) {
        const int parentFrame = model.frames[static_cast<size_t>(frame)].parent;
        const auto found =
            std::find(skeleton.nodeFrames.begin(), skeleton.nodeFrames.end(), parentFrame);
        parents.push_back(found == skeleton.nodeFrames.end()
                              ? -1
                              : static_cast<int>(found - skeleton.nodeFrames.begin()));
    }
    return parents;
}

}
