#include "converter/convert/clump_atomics.h"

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

}
