#include "converter/verify/reference_state.h"

#include "converter/ascii_text.h"
#include "converter/verify/dff_state.h"
#include "converter/verify/loader_frames.h"
#include "converter/verify/object_effect_keys.h"

#include <map>
#include <set>

namespace verify {

namespace {

// The engine reads the 2dfx of the last atomic in stream order that has any,
// every type (CClumpModelInfo::SetClump, 0x4C4F70).
void DescribeEffects(const convert::SourceModel& model, std::vector<std::string>& effects) {
    for (size_t a = model.atomics.size(); a-- > 0;) {
        const convert::SourceGeometry& geometry =
            model.geometries[static_cast<size_t>(model.atomics[a].geometry)];
        if (geometry.effects.empty()) {
            continue;
        }
        for (const formats::Effect2d& effect : geometry.effects) {
            effects.push_back(EffectKey(effect));
        }
        return;
    }
}

// Explains every vanilla frame whose name or parent the frame rules change.
void Explain(const convert::SourceModel& model, const std::vector<int>& treeIndex,
             const LoaderFrames& frames, const std::string& modelName,
             std::vector<std::string>& explanations) {
    std::map<std::string, std::string> parents;
    for (const FrameState& frame : frames.frames) {
        parents[ToLowerAscii(frame.name)] = frame.parent;
    }
    for (size_t i = 0; i < model.frames.size(); ++i) {
        const std::string& vanilla = model.frames[i].name;
        const size_t node = static_cast<size_t>(treeIndex[i]);
        const std::string& loader = frames.nodeFrames[node];
        const int parent = model.frames[i].parent;
        const std::string vanillaParent =
            parent < 0 ? std::string() : model.frames[static_cast<size_t>(parent)].name;
        if (!frames.nodeNotes[node].empty()) {
            explanations.push_back("vanilla frame " + vanilla + ": " + frames.nodeNotes[node]);
        } else if (loader.empty()) {
            explanations.push_back("vanilla frame " + vanilla + " produces no frame");
        } else if (!SameName(loader, vanilla) && !(parent < 0 && SameName(loader, modelName))) {
            explanations.push_back("vanilla frame " + vanilla + " becomes " + loader +
                                   " (format.md 5.4 and 7.1: member frames, extra order, ~)");
        } else if (parent >= 0 && !SameName(parents[ToLowerAscii(loader)], vanillaParent)) {
            explanations.push_back("vanilla frame " + vanilla + ": parent " + vanillaParent +
                                   " becomes " + parents[ToLowerAscii(loader)] +
                                   " (format.md 5.3 and 7.1: parent rules)");
        }
    }
}

// The frames in the order the converter writes their nodes: depth first,
// parents first.
void PreOrder(const std::vector<std::vector<int>>& children, int frame, std::vector<int>& order) {
    order.push_back(frame);
    for (int child : children[static_cast<size_t>(frame)]) {
        PreOrder(children, child, order);
    }
}

}

void BuildReferenceState(const convert::SourceModel& model,
                         const std::vector<convert::FramePlan>& plans,
                         vehicle::VehicleClass vehicleClass, const std::string& modelName,
                         const convert::TextureDictionary& shared,
                         const convert::TextureDictionary& modelTextures, ModelState& state,
                         std::vector<std::string>& explanations) {
    const std::vector<int> atomics = convert::FrameAtomics(model);
    std::vector<int> order;
    for (size_t i = 0; i < model.frames.size(); ++i) {
        if (plans[i].root) {
            PreOrder(convert::NodeChildren(model, plans), static_cast<int>(i), order);
        }
    }
    std::vector<int> treeIndex(model.frames.size(), -1);
    for (size_t n = 0; n < order.size(); ++n) {
        treeIndex[static_cast<size_t>(order[n])] = static_cast<int>(n);
    }
    std::vector<TreeNode> tree;
    std::vector<GeometryState> geometries;
    for (const int i : order) {
        const convert::FramePlan& plan = plans[static_cast<size_t>(i)];
        TreeNode node;
        node.name = plan.nodeName;
        node.part = plan.part;
        node.renderPath = plan.renderPath;
        node.root = plan.root;
        const int parent =
            plan.nodeParent >= 0 ? plan.nodeParent : model.frames[static_cast<size_t>(i)].parent;
        node.parent = parent < 0 ? -1 : treeIndex[static_cast<size_t>(parent)];
        node.local = plan.local;
        if (atomics[static_cast<size_t>(i)] >= 0) {
            const convert::SourceAtomic& atomic =
                model.atomics[static_cast<size_t>(atomics[static_cast<size_t>(i)])];
            node.geometry = static_cast<int>(geometries.size());
            geometries.push_back(DescribeGeometry(
                model.geometries[static_cast<size_t>(atomic.geometry)], atomic));
        }
        tree.push_back(node);
    }
    std::vector<std::string> problems;
    LoaderFrames frames = BuildLoaderFrames(tree, geometries, vehicleClass, modelName, problems);
    for (const std::string& problem : problems) {
        explanations.push_back("vanilla structure: " + problem);
    }
    Explain(model, treeIndex, frames, modelName, explanations);
    state.frames = std::move(frames.frames);
    state.geometries = std::move(frames.geometries);
    DescribeTextures(state.geometries, shared, modelTextures, state.textures);
    DescribeUnusedTextures(state.textures, modelTextures, state.unusedTextures);
    if (model.hasCollision) {
        state.collision = DescribeCollision(model.collision, CollisionPath::kClumpChunk);
    }
    DescribeEffects(model, state.effects);
}

}
