#include "autotest/ped_dump.h"

#include "autotest/clump_dump.h"
#include "autotest/dump_text.h"
#include "autotest/txd_dump.h"
#include "core/log.h"
#include "core/patch.h"
#include "game/debug_addresses.h"
#include "game/game_api.h"
#include "game/rw_api.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <set>
#include <string>

namespace autotest {
namespace {

constexpr uint32_t kFnvOffset = 2166136261u;
constexpr uint32_t kFnvPrime = 16777619u;

// Bone IDs of every frame, sorted, so creation order does not show.
void CollectBones(game::RwFrame* frame, Lines& lines) {
    lines.push_back(Format("bone '%s' id=%d%s", game::FrameName(frame), game::FrameBoneId(frame),
                           game::FrameHierarchy(frame) ? " carries the hierarchy" : ""));
    for (game::RwFrame* child = frame->child; child; child = child->next) {
        CollectBones(child, lines);
    }
}

game::RpHAnimHierarchy* FindHierarchy(game::RwFrame* frame) {
    if (game::RpHAnimHierarchy* hierarchy = game::FrameHierarchy(frame)) {
        return hierarchy;
    }
    for (game::RwFrame* child = frame->child; child; child = child->next) {
        if (game::RpHAnimHierarchy* hierarchy = FindHierarchy(child)) {
            return hierarchy;
        }
    }
    return nullptr;
}

const char* FrameLabel(const game::RwFrame* frame) {
    return frame ? game::FrameName(frame) : "-";
}

Lines HierarchyBlock(const game::RpHAnimHierarchy* hierarchy) {
    if (!hierarchy) {
        return {"hierarchy none"};
    }
    Lines lines = {Format("hierarchy flags=0x%X nodes=%d frame='%s'", hierarchy->flags,
                          hierarchy->numNodes, FrameLabel(hierarchy->parentFrame))};
    for (int32_t i = 0; i < hierarchy->numNodes; ++i) {
        const game::RpHAnimNodeInfo& node = hierarchy->nodeInfo[i];
        lines.push_back(Format("  node %d id=%d index=%d flags=%d frame='%s'", i, node.nodeID,
                               node.nodeIndex, node.flags, FrameLabel(node.frame)));
    }
    return lines;
}

std::string MatrixLine(const game::RwMatrix& m) {
    return "pos=" + ExactVector(m.pos) + " right=" + ExactVector(m.right) +
           " up=" + ExactVector(m.up) + " at=" + ExactVector(m.at) +
           Format(" flags=0x%X", m.flags);
}

// Every vertex as its position and its influences summed per bone, in a set,
// so vertex order and copies do not show.
std::string VertexHashLine(const game::RpSkin& skin, const game::RpGeometry& geometry) {
    std::set<std::string> vertices;
    for (int32_t v = 0; v < geometry.numVertices; ++v) {
        std::map<int, double> influences;
        const uint32_t packed = skin.vertexBoneIndices[v];
        const game::RwMatrixWeights& w = skin.vertexBoneWeights[v];
        const float weights[4] = {w.w0, w.w1, w.w2, w.w3};
        for (int i = 0; i < 4; ++i) {
            if (weights[i] != 0.0f) {
                influences[static_cast<int>((packed >> (8 * i)) & 0xFF)] += weights[i];
            }
        }
        std::string key = Vector(geometry.morphTarget[0].verts[v]);
        for (const auto& [bone, weight] : influences) {
            key += Format(" %d:", bone) + Number(weight);
        }
        vertices.insert(key);
    }
    uint32_t hash = kFnvOffset;
    for (const std::string& vertex : vertices) {
        for (const char c : vertex) {
            hash = (hash ^ static_cast<uint8_t>(c)) * kFnvPrime;
        }
    }
    return Format("skin vertices=%d distinct=%u hash=%08X", geometry.numVertices,
                  static_cast<unsigned>(vertices.size()), hash);
}

// What the vertices actually use, to check the stored used-bone list and
// influence count against: the bones with a non-zero weight, the most bones
// one vertex weights, and the most non-zero weight slots one vertex fills (a
// bone in two slots counts twice).
std::string WeightedLine(const game::RpSkin& skin, const game::RpGeometry& geometry) {
    std::set<int> weighted;
    size_t maxBones = 0;
    size_t maxSlots = 0;
    for (int32_t v = 0; v < geometry.numVertices; ++v) {
        const uint32_t packed = skin.vertexBoneIndices[v];
        const game::RwMatrixWeights& w = skin.vertexBoneWeights[v];
        const float weights[4] = {w.w0, w.w1, w.w2, w.w3};
        std::set<int> bones;
        size_t slots = 0;
        for (int i = 0; i < 4; ++i) {
            if (weights[i] != 0.0f) {
                bones.insert(static_cast<int>((packed >> (8 * i)) & 0xFF));
                ++slots;
            }
        }
        weighted.insert(bones.begin(), bones.end());
        maxBones = std::max(maxBones, bones.size());
        maxSlots = std::max(maxSlots, slots);
    }
    std::string list;
    for (const int bone : weighted) {
        list += Format(list.empty() ? "%d" : ",%d", bone);
    }
    return Format("skin weighted=%u [", static_cast<unsigned>(weighted.size())) + list +
           Format("] maxbones=%u maxslots=%u", static_cast<unsigned>(maxBones),
                  static_cast<unsigned>(maxSlots));
}

Lines SkinBlock(const game::RpAtomic* atomic) {
    const game::RpGeometry* geometry = atomic->geometry;
    const game::RpSkin* skin = geometry ? game::RpSkinGeometryGetSkin(geometry) : nullptr;
    if (!skin) {
        return {"skin none"};
    }
    std::string used;
    for (uint32_t i = 0; i < skin->numUsedBones; ++i) {
        used += Format(i ? ",%u" : "%u", skin->usedBones[i]);
    }
    Lines lines = {Format("skin bones=%u used=%u [", skin->numBones, skin->numUsedBones) + used +
                   Format("] maxweights=%u", skin->maxWeights),
                   WeightedLine(*skin, *geometry)};
    for (uint32_t i = 0; i < skin->numBones; ++i) {
        lines.push_back(Format("  inverse %u ", i) + MatrixLine(skin->skinToBoneMatrices[i]));
    }
    lines.push_back(VertexHashLine(*skin, *geometry));
    return lines;
}

// The pipeline's address changes between runs, so the line names the plugin
// that made it and its variant instead.
std::string PipelineLine(const game::RpAtomic* atomic) {
    const auto address = reinterpret_cast<uintptr_t>(atomic->pipeline);
    if (!address || !core::IsReadable(address + game::kPipelinePluginId, 2 * sizeof(uint32_t))) {
        return "atomic pipeline none";
    }
    const auto* words = reinterpret_cast<const uint32_t*>(address + game::kPipelinePluginId);
    return Format("atomic pipeline plugin=0x%X data=%u", words[0], words[1]);
}

const game::RpAtomic* FirstAtomic(const game::RpClump* clump) {
    const game::RwLLLink* first = clump->atomicList.link.next;
    if (first == &clump->atomicList.link) {
        return nullptr;
    }
    return reinterpret_cast<const game::RpAtomic*>(reinterpret_cast<const uint8_t*>(first) -
                                                   offsetof(game::RpAtomic, inClumpLink));
}

}  // namespace

void DumpPedModel(int32_t modelId, const char* source) {
    void* modelInfo = game::ModelInfo(modelId);
    game::RpClump* clump = modelInfo ? game::ModelClump(modelInfo) : nullptr;
    core::Log("--- dump begin: model %d ---", modelId);
    if (!clump) {
        core::Log("model %d is not loaded", modelId);
        core::Log("--- dump end ---");
        return;
    }
    core::Log("source %s", source);
    auto* root = static_cast<game::RwFrame*>(clump->object.parent);
    Emit(FrameBlock(root));
    Emit(ClumpAtomicOrder(clump));
    Lines bones;
    CollectBones(root, bones);
    std::sort(bones.begin(), bones.end());
    Emit(bones);
    game::RpHAnimHierarchy* hierarchy = FindHierarchy(root);
    Emit(HierarchyBlock(hierarchy));
    if (const game::RpAtomic* atomic = FirstAtomic(clump)) {
        const bool linked = game::RpSkinAtomicGetHAnimHierarchy(atomic) == hierarchy;
        core::Log("atomic hierarchy %s", linked ? "is the frame hierarchy" : "differs");
        core::Log("%s", PipelineLine(atomic).c_str());
        Emit(SkinBlock(atomic));
    }
    Emit(DictionaryBlock("txd", game::ModelTxdIndex(modelInfo)));
    Emit(TxdUsersLines(game::ModelTxdIndex(modelInfo)));
    core::Log("--- dump end ---");
}

}  // namespace autotest
