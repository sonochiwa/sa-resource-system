#include "vehicle/hierarchy_plan.h"

#include "core/log.h"
#include "vehicle/part_collector.h"

#include <map>
#include <set>

namespace vehicle {
namespace {

constexpr const char* kRequiredParts[] = {"chassis", "wheel_lf_dummy", "wheel_lb_dummy",
                                          "wheel_rf_dummy", "wheel_rb_dummy"};

std::string Suffix(const std::string& state, const std::string& lod) {
    std::string suffix;
    if (state == "ok") {
        suffix += "_ok";
    } else if (state == "damaged") {
        suffix += "_dam";
    }
    if (lod == "vlo") {
        suffix += "_vlo";
    }
    return suffix;
}

class Planner {
public:
    Planner(const model::GltfDocument& document, const PartSet& set, VehiclePlan& plan)
        : document_(document), set_(set), plan_(plan), partFrames_(set.parts.size(), -1) {}

    bool Run(const std::string& modelName, std::string& error) {
        AddFrame(modelName, -1, model::Identity());
        for (size_t i = 0; i < set_.parts.size(); ++i) {
            const PartKind kind = set_.parts[i].kind;
            if (kind != PartKind::kUpgrade && kind != PartKind::kExtra &&
                !AddPartFrame(i, ParentFrame(i, false), error)) {
                return false;
            }
        }
        for (size_t i = 0; i < set_.parts.size(); ++i) {
            const PartKind kind = set_.parts[i].kind;
            if ((kind == PartKind::kUpgrade || kind == PartKind::kExtra) &&
                !AddPartFrame(i, ParentFrame(i, true), error)) {
                return false;
            }
        }
        for (size_t i = 0; i < set_.parts.size(); ++i) {
            AddAtomics(i);
        }
        return Validate(error);
    }

private:
    const model::Mat4& NodeTransform(const cgltf_node* node) const {
        return set_.nodeTransforms[cgltf_node_index(&document_.data(), node)];
    }

    int AddFrame(const std::string& name, int parent, const model::Mat4& world) {
        const model::Mat4 parentWorld =
            parent < 0 ? model::Identity() : worlds_[static_cast<size_t>(parent)];
        plan_.frames.push_back(
            {name, parent, model::Multiply(model::InverseAffine(parentWorld), world)});
        worlds_.push_back(world);
        return static_cast<int>(plan_.frames.size() - 1);
    }

    // Nearest enclosing part with a frame of its own. Upgrade mounts need a
    // part with a component ID, extras hang under the chassis.
    int ParentFrame(size_t index, bool secondPass) const {
        const Part& part = set_.parts[index];
        if (secondPass && part.kind == PartKind::kExtra) {
            return ChassisFrame();
        }
        for (int p = part.parentPart; p >= 0; p = set_.parts[static_cast<size_t>(p)].parentPart) {
            const PartKind kind = set_.parts[static_cast<size_t>(p)].kind;
            const bool usable = secondPass ? kind == PartKind::kComponent
                                           : kind == PartKind::kComponent || kind == PartKind::kLoose;
            if (usable) {
                return partFrames_[static_cast<size_t>(p)];
            }
        }
        return secondPass ? ChassisFrame() : 0;
    }

    int ChassisFrame() const {
        for (size_t i = 0; i < set_.parts.size(); ++i) {
            if (set_.parts[i].name.chassis) {
                return partFrames_[i];
            }
        }
        return 0;
    }

    const cgltf_node* Pivot(const Part& part, std::string& error) const {
        std::set<std::string> seen;
        const cgltf_node* plain = nullptr;
        const cgltf_node* ok = nullptr;
        for (const cgltf_node* node : part.roleNodes) {
            const model::NodeExtras& extras = document_.Node(node);
            if (!seen.insert(MemberKey(extras.state, extras.lod)).second) {
                error = "duplicate part member for " + part.frameName;
                return nullptr;
            }
            if (extras.state.empty() && extras.lod.empty() && !plain) {
                plain = node;
            } else if (extras.state == "ok" && !ok) {
                ok = node;
            }
        }
        return plain ? plain : (ok ? ok : part.roleNodes.front());
    }

    bool AddPartFrame(size_t index, int parent, std::string& error) {
        const Part& part = set_.parts[index];
        const cgltf_node* pivot = Pivot(part, error);
        if (!pivot) {
            return false;
        }
        const model::Mat4 world = model::RigidPart(NodeTransform(pivot));
        for (const cgltf_node* node : part.roleNodes) {
            if (!model::NearlyEqual(model::RigidPart(NodeTransform(node)), world)) {
                core::Log("%s: part members have different transforms", part.frameName.c_str());
            }
        }
        std::string name = part.frameName;
        if (part.kind == PartKind::kLoose) {
            const model::NodeExtras& extras = document_.Node(pivot);
            name += Suffix(extras.state, extras.lod);
        }
        partFrames_[index] = AddFrame(name, parent, world);
        return true;
    }

    int ChildFrame(size_t index, const std::string& name) {
        const int pivot = partFrames_[index];
        if (plan_.frames[static_cast<size_t>(pivot)].name == name) {
            return pivot;
        }
        const std::string key = std::to_string(index) + "/" + name;
        const auto found = childFrames_.find(key);
        if (found != childFrames_.end()) {
            return found->second;
        }
        const int frame = AddFrame(name, pivot, worlds_[static_cast<size_t>(pivot)]);
        childFrames_[key] = frame;
        return frame;
    }

    int MemberFrame(size_t index, const std::string& state, const std::string& lod) {
        const Part& part = set_.parts[index];
        if (part.kind == PartKind::kExtra) {
            return partFrames_[index];
        }
        const bool plain = state.empty() && lod.empty();
        if (part.kind == PartKind::kLoose) {
            return ChildFrame(index, part.frameName + Suffix(state, lod));
        }
        if (plain) {
            return part.name.wheel ? ChildFrame(index, "wheel") : partFrames_[index];
        }
        return ChildFrame(index, part.name.base + Suffix(state, lod));
    }

    void AddAtomics(size_t index) {
        const Part& part = set_.parts[index];
        if (part.members.empty()) {
            return;
        }
        if (part.kind == PartKind::kDummy || part.kind == PartKind::kUpgrade ||
            (part.name.wheel && !part.name.mainWheel)) {
            core::Log("%s: meshes ignored; only the main wheel carries one",
                      part.frameName.c_str());
            return;
        }
        // The engine takes the first atomic of an extra's frame, so all of
        // an extra's meshes merge into one.
        const bool merge = part.kind == PartKind::kExtra;
        AtomicPlan atomic = {-1, {}};
        for (const auto& [key, nodes] : part.members) {
            const size_t bar = key.find('|');
            const int frame = MemberFrame(index, key.substr(0, bar), key.substr(bar + 1));
            if (!merge || atomic.frame < 0) {
                atomic = {frame, {}};
            }
            const model::Mat4 toFrame = model::InverseAffine(worlds_[static_cast<size_t>(frame)]);
            for (const cgltf_node* node : nodes) {
                atomic.sources.push_back({node, model::Multiply(toFrame, NodeTransform(node))});
            }
            if (!merge) {
                plan_.atomics.push_back(std::move(atomic));
            }
        }
        if (merge) {
            plan_.atomics.push_back(std::move(atomic));
        }
    }

    bool Validate(std::string& error) const {
        std::set<std::string> names;
        for (const model::FrameSpec& frame : plan_.frames) {
            if (!names.insert(frame.name).second) {
                error = "frame name " + frame.name + " is used twice";
                return false;
            }
        }
        for (const char* required : kRequiredParts) {
            if (names.count(required) == 0) {
                error = std::string("missing part ") + required;
                return false;
            }
        }
        if (names.count("wheel") == 0) {
            error = "the rf wheel has no mesh";
            return false;
        }
        return true;
    }

    const model::GltfDocument& document_;
    const PartSet& set_;
    VehiclePlan& plan_;
    std::vector<int> partFrames_;
    std::vector<model::Mat4> worlds_;
    std::map<std::string, int> childFrames_;
};

}  // namespace

bool PlanAutomobile(const model::GltfDocument& document, const std::string& modelName,
                    VehiclePlan& plan, std::string& error) {
    PartSet set;
    if (!CollectParts(document, set, error)) {
        return false;
    }
    Planner planner(document, set, plan);
    return planner.Run(modelName, error);
}

}  // namespace vehicle
