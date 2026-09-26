#include "converter/convert/anim_skeleton.h"

#include "converter/convert/ped_bones.h"
#include "converter/formats/dff_structure.h"
#include "converter/formats/gta_plugins.h"
#include "converter/formats/skin_plugins.h"
#include "converter/rw_ids.h"

#include <algorithm>

namespace convert {

namespace {

constexpr const char* kSkeletonModel = "male01.dff";

struct FrameInfo {
    std::string name;
    int32_t boneId = -1;
    // The HAnim hierarchy's node IDs in index order; only the hierarchy root has them.
    std::vector<int32_t> hierarchy;
};

bool ReadFrameInfo(const formats::DffFrame& frame, FrameInfo& info, std::string& error) {
    for (const formats::PluginChunk& plugin : frame.plugins) {
        if (plugin.id == kPluginNodeName) {
            formats::NodeName name;
            if (!formats::ParseNodeName(plugin.data, name).Ok()) {
                error = std::string(kSkeletonModel) + ": unreadable frame name";
                return false;
            }
            info.name = name.name;
        } else if (plugin.id == kPluginHAnim) {
            formats::HAnimFrame hanim;
            const formats::ParseStatus status = formats::ParseHAnimFrame(plugin.data, hanim);
            if (!status.Ok()) {
                error = std::string(kSkeletonModel) + ": " + status.message;
                return false;
            }
            info.boneId = hanim.id;
            for (const formats::HAnimNode& node : hanim.nodes) {
                info.hierarchy.push_back(node.id);
            }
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
    if (!std::equal(order.begin(), order.end(), kStockBones.begin(), kStockBones.end(),
                    [](int32_t id, const StockBone& bone) { return id == bone.boneId; })) {
        error = std::string(kSkeletonModel) + ": the HAnim hierarchy differs from the stock bones";
        return false;
    }
    return BuildBones(frames, infos, order, skeleton, error);
}

}
