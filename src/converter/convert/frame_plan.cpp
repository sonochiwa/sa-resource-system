#include "converter/convert/frame_plan.h"

#include "converter/ascii_text.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace convert {

namespace {

constexpr double kIdentityTolerance = 1e-6;
// strncmp prefix of the default and heli render callbacks (SetAtomicRendererCB).
constexpr const char* kAlphaPrefix = "windscreen";

// The engine tests atomic frame names with strstr, case-sensitively, and
// checks _dam before _ok; _vlo is independent.
bool ApplySubstringRule(const std::string& name, PartRole& part) {
    if (name.find("_dam") != std::string::npos) {
        part.state = "damaged";
    } else if (name.find("_ok") != std::string::npos) {
        part.state = "ok";
    }
    if (name.find("_vlo") != std::string::npos) {
        part.lod = "vlo";
    }
    return !part.state.empty() || !part.lod.empty();
}

// The name without the substrings that became state and lod.
std::string StripConventions(std::string name) {
    for (const char* suffix : {"_dam", "_ok", "_vlo"}) {
        for (size_t at = name.find(suffix); at != std::string::npos; at = name.find(suffix)) {
            name.erase(at, std::strlen(suffix));
        }
    }
    return name;
}

bool SameText(const std::string& a, const std::string& b) {
    return ToLowerAscii(a) == ToLowerAscii(b);
}

// Plane, boat and train callbacks decide the alpha pass by material alpha only.
bool UsesAlphaPrefix(VehicleClass vehicleClass) {
    return vehicleClass != VehicleClass::Plane && vehicleClass != VehicleClass::RcPlane &&
           vehicleClass != VehicleClass::Boat && vehicleClass != VehicleClass::Train;
}

// Classes whose extras the engine attaches to the clump root instead of frame ID 1.
bool ExtrasUnderRoot(VehicleClass vehicleClass) {
    return vehicleClass == VehicleClass::Boat || vehicleClass == VehicleClass::Train ||
           vehicleClass == VehicleClass::RcHeli || vehicleClass == VehicleClass::RcPlane ||
           vehicleClass == VehicleClass::Trailer;
}

void SetPivotRole(const PivotEntry& pivot, PartRole& part) {
    part.role = pivot.role;
    part.side = pivot.side;
    part.index = pivot.index;
    part.motion = pivot.motion;
}

class Planner {
public:
    Planner(const SourceModel& source, VehicleClass type, const std::string& model,
            std::vector<FramePlan>& output, std::vector<std::string>& messages)
        : model(source), vehicleClass(type), modelName(model), plans(output), notes(messages),
          children(FrameChildren(source)), atomics(FrameAtomics(source)) {}

    void Run(int root) {
        plans.assign(model.frames.size(), FramePlan{});
        pivots.assign(model.frames.size(), nullptr);
        worlds.assign(model.frames.size(), Matrix4{});
        IndexEngineOrder(root);
        Visit(root, -1, false);
        NumberExtras();
        PlaceFrames(root, Matrix4{});
    }

private:
    const SourceFrame& Frame(int frame) const { return model.frames[static_cast<size_t>(frame)]; }
    FramePlan& Plan(int frame) { return plans[static_cast<size_t>(frame)]; }

    void Note(int frame, const std::string& text) {
        notes.push_back("frame '" + Frame(frame).name + "': " + text);
    }

    // The engine finds frames by name depth first, and RwFrameAddChild puts
    // each new child in front of its siblings, so the last frame of a name in
    // stream order among siblings is found first. Of two frames with one table
    // name only the first found gets the role.
    void IndexEngineOrder(int frame) {
        firstFound.emplace(ToLowerAscii(Frame(frame).name), frame);
        const std::vector<int>& list = children[static_cast<size_t>(frame)];
        for (auto it = list.rbegin(); it != list.rend(); ++it) {
            IndexEngineOrder(*it);
        }
    }

    bool FoundFirst(int frame, const std::string& name) const {
        return firstFound.at(ToLowerAscii(name)) == frame;
    }

    // A pivot the model has under its table name, found first by the engine.
    bool ModelHasPivot(const PivotEntry& pivot) const {
        return firstFound.count(ToLowerAscii(pivot.frame)) != 0;
    }

    void Visit(int frame, int partFrame, bool collapsed) {
        FramePlan& plan = Plan(frame);
        plan.partFrame = partFrame;
        Classify(frame, plan);
        const bool marker = plan.part.role == "dummy" || plan.part.role == "upgradeMount";
        plan.collapsed = collapsed && !marker;
        int childPart = partFrame;
        bool childCollapsed = collapsed;
        const bool part = !plan.part.role.empty() && !plan.root && !marker &&
                          plan.part.role != "extra";
        if (part) {
            childPart = frame;
            const PivotEntry* pivot = pivots[static_cast<size_t>(frame)];
            childCollapsed =
                collapsed || (pivot != nullptr && (pivot->damageable || pivot->mainWheel));
        }
        for (int child : children[static_cast<size_t>(frame)]) {
            Visit(child, childPart, childCollapsed);
        }
    }

    void Classify(int frame, FramePlan& plan) {
        const std::string& name = Frame(frame).name;
        plan.nodeName = name;
        if (Frame(frame).parent < 0) {
            plan.root = true;
            plan.part.role = "root";
            plan.nodeName = modelName;
            return;
        }
        if (ClassifyTableName(frame, name, plan)) {
            return;
        }
        ClassifyRoleless(frame, name, plan);
        if (UsesAlphaPrefix(vehicleClass) && plan.part.role.empty() &&
            atomics[static_cast<size_t>(frame)] >= 0 &&
            name.compare(0, std::strlen(kAlphaPrefix), kAlphaPrefix) == 0) {
            plan.renderPath = "alpha";
        }
    }

    bool ClassifyTableName(int frame, const std::string& name, FramePlan& plan) {
        const PivotEntry* pivot = FindPivotByFrame(vehicleClass, name);
        const DummyEntry* dummy = FindDummyByFrame(vehicleClass, name);
        const UpgradeMountEntry* mount = FindUpgradeMountByFrame(vehicleClass, name);
        const bool extra = HasExtras(vehicleClass) && ExtraNumber(name) > 0;
        if (pivot == nullptr && dummy == nullptr && mount == nullptr && !extra) {
            return false;
        }
        if (!FoundFirst(frame, name)) {
            Note(frame, "another frame of this name is found first; the engine ignores this one");
            return false;
        }
        if (pivot != nullptr) {
            SetPivotRole(*pivot, plan.part);
            pivots[static_cast<size_t>(frame)] = pivot;
            plan.mainWheel = pivot->mainWheel;
        } else if (dummy != nullptr) {
            plan.part.role = "dummy";
            plan.part.dummy = dummy->dummy;
        } else if (mount != nullptr) {
            plan.part.role = "upgradeMount";
            plan.part.upgradeSlot = mount->slot;
            plan.part.state = mount->damaged ? "damaged" : "";
        } else {
            plan.part.role = "extra";
        }
        return true;
    }

    // Suffixes become state and lod. Inside a part the node is a member; a
    // suffixed node outside every part whose stem names a pivot the model
    // has (chassis_vlo beside chassis) joins that part as a second role node.
    void ClassifyRoleless(int frame, const std::string& name, FramePlan& plan) {
        if (!ApplySubstringRule(name, plan.part)) {
            return;
        }
        const std::string base = StripConventions(name);
        plan.nodeName = base;
        if (plan.partFrame >= 0) {
            return;
        }
        for (const PivotEntry& pivot : PivotTable(vehicleClass)) {
            if (SameText(PivotStem(pivot), base) && ModelHasPivot(pivot)) {
                SetPivotRole(pivot, plan.part);
                pivots[static_cast<size_t>(frame)] = &pivot;
                return;
            }
        }
    }

    // The engine files extras in the order its table lists them (extra1 first),
    // not by the digit alone, so a lone extra3 becomes the first extra.
    void NumberExtras() {
        std::vector<int> extras;
        for (size_t i = 0; i < plans.size(); ++i) {
            if (plans[i].part.role == "extra") {
                extras.push_back(static_cast<int>(i));
            }
        }
        std::stable_sort(extras.begin(), extras.end(), [&](int a, int b) {
            return ExtraNumber(Frame(a).name) < ExtraNumber(Frame(b).name);
        });
        for (size_t i = 0; i < extras.size(); ++i) {
            Plan(extras[i]).part.index = static_cast<int>(i + 1);
        }
    }

    int ChassisFrame() const {
        for (size_t i = 0; i < pivots.size(); ++i) {
            if (pivots[i] != nullptr && pivots[i]->id == 1 && plans[i].part.state.empty() &&
                plans[i].part.lod.empty()) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    int RootFrame() const {
        for (size_t i = 0; i < plans.size(); ++i) {
            if (plans[i].root) {
                return static_cast<int>(i);
            }
        }
        return 0;
    }

    // Writes local transforms. Collapsed frames sit at identity. An extra's
    // node hangs from frame ID 1 (or the root) with its vanilla matrix, as
    // CreateInstance places the extra, so its matrix stays as stored.
    void PlaceFrames(int frame, const Matrix4& parentWorld) {
        FramePlan& plan = Plan(frame);
        const Matrix4 vanilla = FromRwFrame(Frame(frame).matrix);
        Matrix4 base = parentWorld;
        if (plan.root) {
            if (!IsIdentity(vanilla, kIdentityTolerance)) {
                notes.push_back("root frame transform dropped; the loader ignores it");
            }
            plan.local = Matrix4{};
        } else if (plan.collapsed) {
            if (!IsIdentity(vanilla, kIdentityTolerance)) {
                Note(frame, "transform discarded, as the engine does when it collapses the part");
            }
            plan.local = Matrix4{};
        } else if (plan.part.role == "extra") {
            const int chassis = ExtrasUnderRoot(vehicleClass) ? -1 : ChassisFrame();
            plan.nodeParent = chassis >= 0 ? chassis : RootFrame();
            base = chassis >= 0 ? worlds[static_cast<size_t>(chassis)] : Matrix4{};
            plan.local = vanilla;
        } else {
            plan.local = vanilla;
        }
        // The transform as the node stores it, so the reference built from the
        // plan sees what the glb holds.
        gltf::Node written;
        SetNodeTransform(GtaToGltf(plan.local), written);
        plan.local = GltfToGta(NodeMatrix(written));
        worlds[static_cast<size_t>(frame)] = Multiply(base, plan.local);
        // Extras last, so the chassis world is known when they are placed.
        std::vector<int> ordered = children[static_cast<size_t>(frame)];
        std::stable_partition(ordered.begin(), ordered.end(),
                              [&](int child) { return Plan(child).part.role != "extra"; });
        for (int child : ordered) {
            PlaceFrames(child, worlds[static_cast<size_t>(frame)]);
        }
    }

    const SourceModel& model;
    VehicleClass vehicleClass;
    std::string modelName;
    std::vector<FramePlan>& plans;
    std::vector<std::string>& notes;
    std::vector<std::vector<int>> children;
    std::vector<int> atomics;
    std::vector<const PivotEntry*> pivots;
    std::vector<Matrix4> worlds;
    std::map<std::string, int> firstFound;
};

}

std::vector<std::vector<int>> FrameChildren(const SourceModel& model) {
    std::vector<std::vector<int>> children(model.frames.size());
    for (size_t i = 0; i < model.frames.size(); ++i) {
        const int parent = model.frames[i].parent;
        if (parent >= 0 && static_cast<size_t>(parent) < model.frames.size()) {
            children[static_cast<size_t>(parent)].push_back(static_cast<int>(i));
        }
    }
    return children;
}

std::vector<std::vector<int>> NodeChildren(const SourceModel& model,
                                           const std::vector<FramePlan>& plans) {
    std::vector<std::vector<int>> children = FrameChildren(model);
    const std::vector<int> atomics = FrameAtomics(model);
    for (size_t pivot = 0; pivot < plans.size(); ++pivot) {
        if (!plans[pivot].mainWheel) {
            continue;
        }
        // PreprocessHierarchy descends through first children to the first
        // frame with an atomic; RwFrameAddChild made the last child in stream
        // order the first one.
        for (size_t frame = pivot; atomics[frame] < 0 && !children[frame].empty();) {
            std::vector<int>& list = children[frame];
            std::rotate(list.begin(), list.end() - 1, list.end());
            frame = static_cast<size_t>(list.front());
        }
    }
    for (size_t frame = 0; frame < plans.size(); ++frame) {
        const int holder = plans[frame].nodeParent;
        const int parent = model.frames[frame].parent;
        if (holder < 0 || parent < 0) {
            continue;
        }
        std::vector<int>& list = children[static_cast<size_t>(parent)];
        list.erase(std::remove(list.begin(), list.end(), static_cast<int>(frame)), list.end());
        children[static_cast<size_t>(holder)].push_back(static_cast<int>(frame));
    }
    return children;
}

std::vector<int> FrameAtomics(const SourceModel& model) {
    std::vector<int> atomics(model.frames.size(), -1);
    for (size_t i = 0; i < model.atomics.size(); ++i) {
        atomics[static_cast<size_t>(model.atomics[i].frame)] = static_cast<int>(i);
    }
    return atomics;
}

bool PlanFrames(const SourceModel& model, VehicleClass vehicleClass, const std::string& modelName,
                std::vector<FramePlan>& plans, std::vector<std::string>& notes,
                std::string& error) {
    int root = -1;
    for (size_t i = 0; i < model.frames.size(); ++i) {
        if (model.frames[i].parent < 0) {
            if (root >= 0) {
                error = "the clump has more than one root frame";
                return false;
            }
            root = static_cast<int>(i);
        }
    }
    std::vector<int> perFrame(model.frames.size(), 0);
    for (const SourceAtomic& atomic : model.atomics) {
        if (++perFrame[static_cast<size_t>(atomic.frame)] > 1) {
            error = "frame '" + model.frames[static_cast<size_t>(atomic.frame)].name +
                    "' carries more than one atomic";
            return false;
        }
    }
    if (root < 0) {
        error = "the clump has no root frame";
        return false;
    }
    Planner(model, vehicleClass, modelName, plans, notes).Run(root);
    return true;
}

}
