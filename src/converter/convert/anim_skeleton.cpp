#include "converter/convert/anim_skeleton.h"

#include "converter/formats/dff_structure.h"
#include "converter/formats/gta_plugins.h"

#include <algorithm>
#include <iterator>

namespace convert {

namespace {

constexpr const char* kSkeletonModel = "male01.dff";
constexpr uint32_t kNodeNamePlugin = 0x253F2FE;
constexpr uint32_t kHAnimPlugin = 0x11E;
// HAnim node entry: node ID, node index, flags.
constexpr size_t kHAnimNodeSize = 12;

// Bone IDs of the stock ped skeleton in HAnim order (format.md 6.1).
constexpr int32_t kStockBoneOrder[] = {0,  1,  2,  3,  4,  5,  8,  6,  7,  31, 32,
                                       33, 34, 35, 36, 21, 22, 23, 24, 25, 26, 302,
                                       301, 201, 41, 42, 43, 44, 51, 52, 53, 54};

struct FrameInfo {
    std::string name;
    int32_t boneId = -1;
    // The HAnim hierarchy's node IDs in index order; only the hierarchy root has them.
    std::vector<int32_t> hierarchy;
};

bool ParseHAnim(formats::ByteSpan data, FrameInfo& frame, std::string& error) {
    formats::ByteReader reader(data);
    reader.Skip(4);
    frame.boneId = reader.I32();
    const uint32_t count = reader.U32();
    if (count > 0) {
        reader.Skip(8);
        if (reader.HasItems(count, kHAnimNodeSize)) {
            for (uint32_t i = 0; i < count; ++i) {
                frame.hierarchy.push_back(reader.I32());
                reader.Skip(8);
            }
        }
    }
    const formats::ParseStatus status = reader.Finish("the HAnim plugin");
    if (!status.Ok()) {
        error = std::string(kSkeletonModel) + ": " + status.message;
        return false;
    }
    return true;
}

bool ReadFrameInfo(const formats::DffFrame& frame, FrameInfo& info, std::string& error) {
    for (const formats::PluginChunk& plugin : frame.plugins) {
        if (plugin.id == kNodeNamePlugin) {
            formats::NodeName name;
            if (!formats::ParseNodeName(plugin.data, name).Ok()) {
                error = std::string(kSkeletonModel) + ": unreadable frame name";
                return false;
            }
            info.name = name.name;
        } else if (plugin.id == kHAnimPlugin && !ParseHAnim(plugin.data, info, error)) {
            return false;
        }
    }
    return true;
}

// The bone's transform relative to its nearest bone ancestor, or to the
// clump root frame for the first bone.
Matrix4 LocalToBoneParent(const std::vector<formats::DffFrame>& frames,
                          const std::vector<FrameInfo>& infos, size_t frame, int& parentFrame) {
    Matrix4 local = FromRwFrame(frames[frame].matrix);
    int parent = frames[frame].parent;
    while (parent >= 0 && infos[static_cast<size_t>(parent)].boneId < 0 &&
           frames[static_cast<size_t>(parent)].parent >= 0) {
        local = Multiply(FromRwFrame(frames[static_cast<size_t>(parent)].matrix), local);
        parent = frames[static_cast<size_t>(parent)].parent;
    }
    parentFrame = parent;
    return local;
}

bool BuildBones(const std::vector<formats::DffFrame>& frames, const std::vector<FrameInfo>& infos,
                const std::vector<int32_t>& order, PedSkeleton& skeleton, std::string& error) {
    std::vector<int> boneOfFrame(frames.size(), -1);
    for (size_t i = 0; i < order.size(); ++i) {
        for (size_t f = 0; f < infos.size(); ++f) {
            if (infos[f].boneId == order[i]) {
                boneOfFrame[f] = static_cast<int>(i);
            }
        }
    }
    if (static_cast<size_t>(std::count_if(boneOfFrame.begin(), boneOfFrame.end(),
                                          [](int bone) { return bone >= 0; })) != order.size()) {
        error = std::string(kSkeletonModel) + ": every stock bone needs exactly one frame";
        return false;
    }
    skeleton.bones.resize(order.size());
    for (size_t f = 0; f < frames.size(); ++f) {
        const int bone = boneOfFrame[f];
        if (bone < 0) {
            continue;
        }
        SkeletonBone& target = skeleton.bones[static_cast<size_t>(bone)];
        int parentFrame = -1;
        target.name = infos[f].name;
        target.boneId = infos[f].boneId;
        target.local = LocalToBoneParent(frames, infos, f, parentFrame);
        target.parent = parentFrame >= 0 ? boneOfFrame[static_cast<size_t>(parentFrame)] : -1;
        if (target.parent < 0 && bone != 0) {
            error = std::string(kSkeletonModel) + ": bone " + std::to_string(target.boneId) +
                    " has no parent bone";
            return false;
        }
    }
    return true;
}

}

int PedSkeleton::Find(int32_t boneId) const {
    for (size_t i = 0; i < bones.size(); ++i) {
        if (bones[i].boneId == boneId) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool LoadPedSkeleton(GameFiles& files, PedSkeleton& skeleton, std::string& error) {
    std::vector<uint8_t> bytes;
    if (!files.ReadImgEntry(kSkeletonModel, bytes, error)) {
        return false;
    }
    formats::DffFile dff;
    const formats::ParseStatus status = formats::ReadDffFile({bytes.data(), bytes.size()}, dff);
    if (!status.Ok() || dff.clumps.size() != 1) {
        error = std::string(kSkeletonModel) + ": " +
                (status.Ok() ? "expected one clump" : status.message);
        return false;
    }
    const std::vector<formats::DffFrame>& frames = dff.clumps[0].frames;
    std::vector<FrameInfo> infos(frames.size());
    std::vector<int32_t> order;
    for (size_t i = 0; i < frames.size(); ++i) {
        if (!ReadFrameInfo(frames[i], infos[i], error)) {
            return false;
        }
        if (!infos[i].hierarchy.empty()) {
            order = infos[i].hierarchy;
        }
    }
    if (!std::equal(order.begin(), order.end(), std::begin(kStockBoneOrder),
                    std::end(kStockBoneOrder))) {
        error = std::string(kSkeletonModel) + ": the HAnim hierarchy differs from the stock bones";
        return false;
    }
    return BuildBones(frames, infos, order, skeleton, error);
}

}
