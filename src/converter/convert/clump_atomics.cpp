#include "converter/convert/clump_atomics.h"

#include <algorithm>

namespace convert {

namespace {

// RwFrame names hold 23 characters and the terminator.
constexpr size_t kMaxFrameName = 23;

}

std::vector<AtomicNode> PlaceClumpAtomics(const SourceModel& model, const std::vector<bool>& joints,
                                          const std::string& modelName) {
    std::vector<AtomicNode> placed(model.atomics.size());
    std::vector<bool> taken(model.frames.size(), false);
    std::vector<size_t> named(model.frames.size(), 0);
    for (size_t a = 0; a < model.atomics.size(); ++a) {
        const SourceAtomic& atomic = model.atomics[a];
        const size_t frame = static_cast<size_t>(atomic.frame);
        const bool skinned = model.geometries[static_cast<size_t>(atomic.geometry)].hasSkin;
        const bool bone = !skinned && frame < joints.size() && joints[frame];
        AtomicNode& node = placed[a];
        if (!skinned && !bone && !taken[frame]) {
            taken[frame] = true;
            node.onFrame = true;
            continue;
        }
        node.newFrame = !skinned && !bone;
        const std::string suffix =
            "_mesh" + (named[frame] > 0 ? std::to_string(named[frame]) : std::string());
        ++named[frame];
        const std::string& frameName = model.frames[frame].name;
        std::string base = frameName.empty() ? modelName : frameName;
        if (node.newFrame && base.size() + suffix.size() > kMaxFrameName) {
            base.resize(kMaxFrameName - suffix.size());
        }
        node.name = base + suffix;
    }
    return placed;
}

std::vector<int> OrderAtomicNodes(gltf::Document& document, const std::vector<int>& meshNodes) {
    std::vector<int> slots;
    for (const int node : meshNodes) {
        if (node >= 0 && document.nodes[static_cast<size_t>(node)].mesh >= 0 &&
            std::find(slots.begin(), slots.end(), node) == slots.end()) {
            slots.push_back(node);
        }
    }
    const std::vector<int> wanted = slots;
    std::sort(slots.begin(), slots.end());
    std::vector<int> remap(document.nodes.size());
    for (size_t i = 0; i < remap.size(); ++i) {
        remap[i] = static_cast<int>(i);
    }
    for (size_t i = 0; i < wanted.size(); ++i) {
        remap[static_cast<size_t>(wanted[i])] = slots[i];
    }
    std::vector<gltf::Node> moved(document.nodes.size());
    for (size_t i = 0; i < remap.size(); ++i) {
        moved[static_cast<size_t>(remap[i])] = std::move(document.nodes[i]);
    }
    const auto renumber = [&](int& node) { node = node >= 0 ? remap[node] : node; };
    for (gltf::Node& node : moved) {
        std::for_each(node.children.begin(), node.children.end(), renumber);
    }
    std::for_each(document.sceneNodes.begin(), document.sceneNodes.end(), renumber);
    for (gltf::Skin& skin : document.skins) {
        std::for_each(skin.joints.begin(), skin.joints.end(), renumber);
    }
    for (gltf::Animation& animation : document.animations) {
        for (gltf::AnimationChannel& channel : animation.channels) {
            renumber(channel.node);
        }
    }
    document.nodes = std::move(moved);
    return remap;
}

}
