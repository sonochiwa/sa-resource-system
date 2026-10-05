#include "converter/verify/engine_compare.h"

#include "converter/ascii_text.h"
#include "converter/verify/engine_geometry.h"
#include "converter/verify/vehicle_setup.h"

#include <algorithm>
#include <cstring>

namespace verify {

namespace {

// How the engine tells a clump's frames apart, and which it keeps in the
// hierarchy, per frame; and the frame each atomic ends on.
struct FrameMap {
    std::vector<std::string> keys;
    std::vector<bool> destroyed;
    std::vector<bool> detached;
    // Vehicles: a table search found the frame (VehicleSetup::found).
    std::vector<bool> found;
    // Vehicles: the engine read the frame's matrix before it destroyed any
    // frame: a found frame and its ancestors, which place dummies and mounts.
    std::vector<bool> read;
    std::vector<int> atomicFrames;

    bool Gone(size_t frame) const { return destroyed[frame] || detached[frame]; }
    // Compared: kept in the hierarchy, or read before the engine dropped it.
    bool Compared(size_t frame) const { return !Gone(frame) || read[frame]; }
    // The frame of the key, or -1.
    int Find(const std::string& key) const {
        const auto it = std::find(keys.begin(), keys.end(), key);
        return it == keys.end() ? -1 : static_cast<int>(it - keys.begin());
    }
};

bool PairsByBone(LoaderLayout layout) {
    return layout == LoaderLayout::kPed || layout == LoaderLayout::kNamedClump;
}

// Joints of peds and named clumps pair by bone ID, which the engine finds them
// by (RpHAnimIDGetIndex); other frames by name, as the engine's frame
// searches compare names. The clump root pairs with the root: no frame search
// looks at its name. Vehicles pair as the engine's table searches find their
// frames (vehicle_setup.h).
FrameMap MapFrames(const EngineClump& clump, LoaderLayout layout,
                   vehicle::VehicleClass vehicleClass) {
    FrameMap map;
    if (layout == LoaderLayout::kVehicle) {
        VehicleSetup setup = SetUpVehicle(clump, vehicleClass);
        map.keys = std::move(setup.keys);
        map.destroyed = std::move(setup.destroyed);
        map.detached = std::move(setup.detached);
        map.found = std::move(setup.found);
        map.atomicFrames = std::move(setup.atomicFrames);
        map.read.assign(clump.frames.size(), false);
        for (size_t i = 0; i < clump.frames.size(); ++i) {
            for (int frame = map.found[i] ? static_cast<int>(i) : -1;
                 frame >= 0 && static_cast<size_t>(frame) < clump.frames.size();
                 frame = clump.frames[static_cast<size_t>(frame)].parent) {
                map.read[static_cast<size_t>(frame)] = true;
            }
        }
        return map;
    }
    for (const EngineFrame& frame : clump.frames) {
        const bool bone = PairsByBone(layout) && frame.boneId >= 0;
        map.keys.push_back(frame.parent < 0 ? "(root)"
                           : bone          ? "bone " + std::to_string(frame.boneId)
                                           : ToLowerAscii(frame.name));
    }
    map.destroyed.assign(clump.frames.size(), false);
    map.detached.assign(clump.frames.size(), false);
    map.found.assign(clump.frames.size(), false);
    map.read.assign(clump.frames.size(), false);
    for (const EngineAtomic& atomic : clump.atomics) {
        map.atomicFrames.push_back(atomic.frame);
    }
    return map;
}

std::string KeyOf(const FrameMap& map, int frame) {
    return frame >= 0 && static_cast<size_t>(frame) < map.keys.size()
               ? map.keys[static_cast<size_t>(frame)]
               : std::string("-");
}

// The children the engine keeps in the hierarchy, in frame order:
// RwFrameAddChild puts a frame first among its siblings, so the sibling order
// follows the frame order within a parent; across parents it leaves no trace.
std::vector<std::string> KeptChildren(const EngineClump& clump, const FrameMap& map,
                                      int parent) {
    std::vector<std::string> children;
    for (size_t k = 0; k < clump.frames.size(); ++k) {
        if (clump.frames[k].parent == parent && !map.Gone(k)) {
            children.push_back(map.keys[k]);
        }
    }
    return children;
}

void CompareChildren(const EngineClump& a, const FrameMap& left, const EngineClump& b,
                     const FrameMap& right, CompareReport& report) {
    for (size_t i = 0; i < b.frames.size(); ++i) {
        const int found = left.Find(right.keys[i]);
        if (found < 0 || right.Gone(i) || left.Gone(static_cast<size_t>(found))) {
            continue;
        }
        const std::vector<std::string> mine = KeptChildren(b, right, static_cast<int>(i));
        const std::vector<std::string> theirs = KeptChildren(a, left, found);
        if (mine != theirs) {
            report.differences.push_back("engine: children of " + right.keys[i] + " " +
                                         JoinedNames(theirs) + " in the DFF, " +
                                         JoinedNames(mine) + " in the loader");
        }
    }
    for (size_t i = 0; i < a.frames.size(); ++i) {
        const int found = right.Find(left.keys[i]);
        if (left.Compared(i) && (found < 0 || !right.Compared(static_cast<size_t>(found)))) {
            report.differences.push_back("engine: frame " + left.keys[i] + " only in the DFF");
        }
    }
}

// A frame of the pair named differently: a ped joint takes the stock name of
// its bone ID; a vehicle extra the name of its slot; a vehicle frame no table
// search finds keeps its name without the engine reading it.
void ExplainName(const EngineFrame& x, const EngineFrame& y, const std::string& key,
                 bool found, CompareReport& report) {
    if (ToLowerAscii(x.name) == ToLowerAscii(y.name)) {
        return;
    }
    if (key.compare(0, 6, "extra ") == 0) {
        report.explained.push_back("engine: extra frame " + x.name + " is named " + y.name +
                                   ": the engine takes the extras by name into slots in name "
                                   "order, " + key + " in both, and reads no other name "
                                   "(CVehicleModelInfo::PreprocessHierarchy, format.md 7.1)");
    } else if (key.compare(0, 5, "bone ") == 0) {
        report.explained.push_back("engine: joint " + x.name + " is named " + y.name +
                                   ", the stock name of its bone ID");
    } else if (!found) {
        report.explained.push_back("engine: frame " + x.name + " is named " + y.name +
                                   ": no engine name search reaches it (format.md 5.4)");
    } else {
        report.differences.push_back("engine: frame " + key + " is named " + x.name +
                                     " in the DFF, " + y.name + " in the loader");
    }
}

void CompareFrames(const EngineClump& a, const FrameMap& left, const EngineClump& b,
                   const FrameMap& right, CompareReport& report) {
    CompareChildren(a, left, b, right, report);
    for (size_t i = 0; i < b.frames.size(); ++i) {
        const int found = left.Find(right.keys[i]);
        if (b.frames[i].parent < 0 || found < 0 || !right.Compared(i) ||
            !left.Compared(static_cast<size_t>(found))) {
            continue;
        }
        const EngineFrame& x = a.frames[static_cast<size_t>(found)];
        const EngineFrame& y = b.frames[i];
        ExplainName(x, y, right.keys[i], right.found[i] || left.found[static_cast<size_t>(found)],
                    report);
        // The engine takes an extra out of the hierarchy and gives it a frame
        // of its own with the extra frame's matrix (CVehicleModelInfo::
        // CreateInstance); a frame below a destroyed dummy is left alone.
        const bool attached = !right.detached[i] && !left.detached[static_cast<size_t>(found)];
        if (attached && KeyOf(left, x.parent) != KeyOf(right, y.parent)) {
            report.differences.push_back("engine: frame " + right.keys[i] + " hangs from " +
                                         KeyOf(left, x.parent) + " in the DFF, " +
                                         KeyOf(right, y.parent) + " in the loader");
        }
        if (std::memcmp(x.matrix.data(), y.matrix.data(), sizeof(x.matrix)) != 0) {
            report.differences.push_back("engine: frame " + right.keys[i] + " matrix " +
                                         FloatText(x.matrix.data(), 12) + " in the DFF, " +
                                         FloatText(y.matrix.data(), 12) + " in the loader");
        }
    }
}

// HAnim data on a clump the loader builds without it: the game reads a
// clump's HAnim data only through a skin (format.md 9.2).
void ExplainRigidHAnim(const EngineClump& clump, LoaderLayout layout, CompareReport& report) {
    if (PairsByBone(layout) || layout == LoaderLayout::kVehicle) {
        return;
    }
    size_t frames = 0;
    for (const EngineFrame& frame : clump.frames) {
        frames += frame.boneId >= 0 ? 1 : 0;
    }
    if (frames > 0) {
        report.explained.push_back("engine: " + std::to_string(frames) +
                                   " frames carry HAnim data in the DFF only; the game reads it "
                                   "only through a skin, which the clump has not (format.md 9.2)");
    }
}

// Vehicles: the render callbacks read the name of each atomic's frame before
// the engine collapses any part (CVehicleModelInfo::SetAtomicRenderCallbacks).
void CompareRenderNames(const EngineClump& a, const EngineClump& b, size_t atomic,
                        vehicle::VehicleClass vehicleClass, CompareReport& report) {
    const auto name = [atomic](const EngineClump& clump) {
        const int frame = clump.atomics[atomic].frame;
        return frame >= 0 && static_cast<size_t>(frame) < clump.frames.size()
                   ? clump.frames[static_cast<size_t>(frame)].name
                   : std::string();
    };
    const std::string x = name(a);
    const std::string y = name(b);
    if (x == y) {
        return;
    }
    const std::string where = "engine: atomic " + std::to_string(atomic) + " on frame " + y;
    if (RenderNameTests(x, vehicleClass) != RenderNameTests(y, vehicleClass)) {
        report.differences.push_back(where + ", " + x + " in the DFF: the render callbacks "
                                     "read the names differently");
    } else if (ToLowerAscii(x) != ToLowerAscii(y)) {
        report.explained.push_back(where + ", " + x + " in the DFF: the render callbacks read "
                                   "both alike (format.md 5.4, 7.1)");
    }
}

// GetNameAndDamage reads a frame name ending in "_dam" as the damaged model.
bool IsDamaged(const EngineClump& clump, const EngineAtomic& atomic) {
    const std::string name =
        atomic.frame >= 0 && static_cast<size_t>(atomic.frame) < clump.frames.size()
            ? ToLowerAscii(clump.frames[static_cast<size_t>(atomic.frame)].name)
            : std::string();
    return name.size() >= 4 && name.compare(name.size() - 4, 4, "_dam") == 0;
}

// Atomic models: the engine keeps the model's atomic and the damaged one by
// the frame name (CFileLoader::SetRelatedModelInfoCB), whatever their order.
void CompareAtomicModel(const EngineClump& a, const EngineClump& b, CompareReport& report) {
    for (const bool damaged : {false, true}) {
        const EngineAtomic* left = nullptr;
        const EngineAtomic* right = nullptr;
        for (const EngineAtomic& atomic : a.atomics) {
            left = !left && IsDamaged(a, atomic) == damaged ? &atomic : left;
        }
        for (const EngineAtomic& atomic : b.atomics) {
            right = !right && (atomic.frame == 1) == damaged ? &atomic : right;
        }
        const std::string where = damaged ? "engine: damaged atomic" : "engine: atomic";
        if (!left || !right) {
            if (left || right) {
                report.differences.push_back(where + (left ? " only in the DFF"
                                                           : " only in the loader"));
            }
            continue;
        }
        CompareEngineGeometry(where, left->geometry, right->geometry, report);
    }
}

}

void CompareEngineClumps(const EngineClump& reference, const EngineClump& converted,
                         LoaderLayout layout, vehicle::VehicleClass vehicleClass,
                         CompareReport& report) {
    if (layout == LoaderLayout::kAtomicObject) {
        CompareAtomicModel(reference, converted, report);
        return;
    }
    const FrameMap left = MapFrames(reference, layout, vehicleClass);
    const FrameMap right = MapFrames(converted, layout, vehicleClass);
    ExplainRigidHAnim(reference, layout, report);
    CompareFrames(reference, left, converted, right, report);
    std::vector<std::string> leftAtomics;
    std::vector<std::string> rightAtomics;
    for (const int frame : left.atomicFrames) {
        leftAtomics.push_back(KeyOf(left, frame));
    }
    for (const int frame : right.atomicFrames) {
        rightAtomics.push_back(KeyOf(right, frame));
    }
    if (leftAtomics.size() != rightAtomics.size()) {
        report.differences.push_back("engine: atomics " + JoinedNames(leftAtomics) +
                                     " in the DFF, " + JoinedNames(rightAtomics) +
                                     " in the loader");
        return;
    }
    // Atomics pair in clump order, each on the frame the engine leaves it on.
    for (size_t i = 0; i < rightAtomics.size(); ++i) {
        const std::string where = "engine: atomic " + std::to_string(i) + " on " + rightAtomics[i];
        if (leftAtomics[i] != rightAtomics[i]) {
            report.differences.push_back(where + ", on " + leftAtomics[i] + " in the DFF");
        }
        if (layout == LoaderLayout::kVehicle) {
            CompareRenderNames(reference, converted, i, vehicleClass, report);
        }
        CompareEngineGeometry(where, reference.atomics[i].geometry,
                              converted.atomics[i].geometry, report);
    }
}

void CompareEngine(const convert::SourceModel& model, const std::filesystem::path& glbPath,
                   LoaderLayout layout, const std::string& modelName,
                   const std::string& vehicleType, CompareReport& report) {
    EngineClump converted;
    std::string error;
    vehicle::VehicleClass vehicleClass = vehicle::VehicleClass::kAutomobile;
    if (layout == LoaderLayout::kVehicle &&
        !vehicle::ClassFromVehicleType(vehicleType, vehicleClass)) {
        report.differences.push_back("engine: unknown vehicleType " + vehicleType);
        return;
    }
    if (!LoaderEngineClump(glbPath, layout, modelName, vehicleType, converted, error)) {
        report.differences.push_back("engine: the loader rejects the glb: " + error);
        return;
    }
    const size_t before = report.differences.size();
    CompareEngineClumps(DffEngineClump(model), converted, layout, vehicleClass, report);
    report.summary.push_back("engine: " + std::to_string(converted.atomics.size()) +
                             " atomics, " + std::to_string(report.differences.size() - before) +
                             " differences");
}

}
