#include "converter/convert/frame_plan.h"

#include "converter/ascii_text.h"
#include "converter/convert/transform.h"

#include <algorithm>
#include <map>

namespace convert {

namespace {

constexpr double kIdentityTolerance = 1e-6;

struct Suffix {
    const char* text;
    const char* state;
    const char* lod;
    const char* word;
};

constexpr Suffix kSuffixes[] = {
    {"_ok", "ok", "", "ok"},
    {"_dam", "damaged", "", "damaged"},
    {"_vlo", "", "vlo", "vlo"},
};

// The engine tests atomic names with strstr, case-sensitively; the converter
// maps a suffix at the end of the name to a field.
const Suffix* SplitSuffix(const std::string& name, std::string& base) {
    for (const Suffix& suffix : kSuffixes) {
        const std::string text = suffix.text;
        if (name.size() > text.size() &&
            name.compare(name.size() - text.size(), text.size(), text) == 0) {
            base = name.substr(0, name.size() - text.size());
            return &suffix;
        }
    }
    return nullptr;
}

void ApplySuffix(const Suffix& suffix, PartRole& part) {
    part.state = suffix.state;
    part.lod = suffix.lod;
}

bool SameText(const std::string& a, const std::string& b) {
    return ToLowerAscii(a) == ToLowerAscii(b);
}

const PivotEntry* FindPivotByStem(VehicleClass vehicleClass, const std::string& stem) {
    for (const PivotEntry& entry : PivotTable(vehicleClass)) {
        if (SameText(PivotStem(entry), stem)) {
            return &entry;
        }
    }
    return nullptr;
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
        IndexEngineOrder(root);
        Visit(root, -1, false);
        NumberExtras();
    }

private:
    void Note(int frame, const std::string& text) {
        notes.push_back("frame '" + model.frames[static_cast<size_t>(frame)].name + "': " + text);
    }

    // The engine finds frames by name depth first, and RwFrameAddChild puts
    // each new child in front of its siblings, so the last frame of a name in
    // stream order among siblings is found first. Of two frames with one table
    // name only the first found gets the role.
    void IndexEngineOrder(int frame) {
        firstFound.emplace(ToLowerAscii(model.frames[static_cast<size_t>(frame)].name), frame);
        const std::vector<int>& list = children[static_cast<size_t>(frame)];
        for (auto it = list.rbegin(); it != list.rend(); ++it) {
            IndexEngineOrder(*it);
        }
    }

    bool FoundFirst(int frame, const std::string& name) const {
        return firstFound.at(ToLowerAscii(name)) == frame;
    }

    const PivotEntry* PartPivot(int partFrame) const {
        return partFrame < 0 ? nullptr : pivots[static_cast<size_t>(partFrame)];
    }

    void Visit(int frame, int partFrame, bool collapsed) {
        FramePlan& plan = plans[static_cast<size_t>(frame)];
        plan.partFrame = partFrame;
        Classify(frame, plan);
        const bool marker = plan.part.role == "dummy" || plan.part.role == "upgradeMount";
        plan.collapsed = collapsed && !marker;
        const Matrix4 local = FromRwFrame(model.frames[static_cast<size_t>(frame)].matrix);
        if (plan.collapsed && !IsIdentity(local, kIdentityTolerance)) {
            Note(frame, "transform discarded, as the engine does when it collapses the part");
        }
        int childPart = partFrame;
        bool childCollapsed = collapsed;
        if (!plan.part.role.empty() && !plan.root) {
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
        const std::string& name = model.frames[static_cast<size_t>(frame)].name;
        plan.nodeName = name;
        if (model.frames[static_cast<size_t>(frame)].parent < 0) {
            plan.root = true;
            plan.part.role = "root";
            plan.nodeName = modelName;
            return;
        }
        if (ClassifyTableName(frame, name, plan)) {
            return;
        }
        std::string base;
        const Suffix* suffix = SplitSuffix(name, base);
        if (suffix != nullptr) {
            ClassifySuffixed(frame, base, *suffix, plan);
            return;
        }
        ClassifyPlain(frame, name, plan);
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

    void ClassifySuffixed(int frame, const std::string& base, const Suffix& suffix,
                          FramePlan& plan) {
        const PivotEntry* partPivot = PartPivot(plan.partFrame);
        ApplySuffix(suffix, plan.part);
        if (partPivot != nullptr && SameText(PivotStem(*partPivot), base)) {
            plan.nodeName = base + " " + suffix.word;
            return;
        }
        if (const PivotEntry* pivot = FindPivotByStem(vehicleClass, base)) {
            SetPivotRole(*pivot, plan.part);
            pivots[static_cast<size_t>(frame)] = pivot;
            return;
        }
        plan.nodeName = base;
        if (plan.partFrame >= 0) {
            Note(frame, "member of a part with another name; the loader merges its mesh into the " +
                            std::string("part's ") + suffix.text + " mesh");
        }
    }

    void ClassifyPlain(int frame, const std::string& name, FramePlan& plan) {
        const PivotEntry* partPivot = PartPivot(plan.partFrame);
        const bool meshFrame = partPivot != nullptr && partPivot->meshFrame != nullptr &&
                               SameText(name, partPivot->meshFrame) &&
                               model.frames[static_cast<size_t>(frame)].parent == plan.partFrame;
        if (meshFrame && CanMerge(frame, plan.partFrame)) {
            plan.mergedIntoPivot = true;
            return;
        }
        if (LoaderRewritesName(name, vehicleClass)) {
            Note(frame, "the loader rewrites this name to node<N>");
        }
    }

    bool CanMerge(int frame, int pivotFrame) const {
        const Matrix4 local = FromRwFrame(model.frames[static_cast<size_t>(frame)].matrix);
        return atomics[static_cast<size_t>(frame)] >= 0 &&
               atomics[static_cast<size_t>(pivotFrame)] < 0 &&
               children[static_cast<size_t>(frame)].empty() &&
               IsIdentity(local, kIdentityTolerance);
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
            return ExtraNumber(model.frames[static_cast<size_t>(a)].name) <
                   ExtraNumber(model.frames[static_cast<size_t>(b)].name);
        });
        for (size_t i = 0; i < extras.size(); ++i) {
            FramePlan& plan = plans[static_cast<size_t>(extras[i])];
            plan.part.index = static_cast<int>(i + 1);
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
