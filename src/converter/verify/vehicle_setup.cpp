#include "converter/verify/vehicle_setup.h"

#include "converter/ascii_text.h"

#include <cstring>
#include <map>

namespace verify {

namespace {

constexpr char kLoaderMarker = '~';
constexpr int kExtraCount = 6;

enum RenderTest : uint32_t {
    kLowDetail = 1 << 0,
    kDamaged = 1 << 1,
    kIntact = 1 << 2,
    kAlphaPrefix = 1 << 3,
    kMainRotor = 1 << 4,
    kTailRotor = 1 << 5,
    kBoatHull = 1 << 6,
};

bool Contains(const std::string& name, const char* text) {
    return name.find(text) != std::string::npos;
}

// The name of a frame no table search finds, as the loader's frame rules give
// it (format.md 5.4): without the loader's "~", and with "_dam" (else "_ok")
// and "_vlo", which the converter reads into state and lod, at the end.
std::string RuleName(std::string name) {
    if (!name.empty() && name.front() == kLoaderMarker) {
        name.erase(0, 1);
    }
    const bool damaged = Contains(name, "_dam");
    const bool intact = !damaged && Contains(name, "_ok");
    const bool low = Contains(name, "_vlo");
    for (const char* convention : {"_dam", "_ok", "_vlo"}) {
        for (size_t at = name.find(convention); at != std::string::npos;
             at = name.find(convention)) {
            name.erase(at, std::strlen(convention));
        }
    }
    return ToLowerAscii(name + (damaged ? "_dam" : (intact ? "_ok" : "")) + (low ? "_vlo" : ""));
}

class Setup {
public:
    Setup(const EngineClump& clump, vehicle::VehicleClass vehicleClass)
        : clump_(clump), class_(vehicleClass), children_(clump.frames.size()),
          ids_(clump.frames.size(), 0) {
        result_.keys.assign(clump.frames.size(), std::string());
        result_.found.assign(clump.frames.size(), false);
        result_.destroyed.assign(clump.frames.size(), false);
        result_.detached.assign(clump.frames.size(), false);
        // RwFrameAddChild puts each new child first.
        for (size_t i = clump.frames.size(); i-- > 0;) {
            const int parent = clump.frames[i].parent;
            if (parent >= 0 && static_cast<size_t>(parent) < clump.frames.size()) {
                children_[static_cast<size_t>(parent)].push_back(static_cast<int>(i));
            }
        }
    }

    VehicleSetup Run() {
        for (const vehicle::PivotEntry& part : vehicle::Pivots(class_)) {
            const int frame = part.id != 0 ? FindByName(part.frame) : -1;
            if (frame >= 0) {
                ids_[static_cast<size_t>(frame)] = part.id;
                Found(frame, std::string("part ") + part.frame);
            }
        }
        for (const vehicle::DummyEntry& dummy : vehicle::Dummies(class_)) {
            const int frame = FindByName(dummy.frame);
            if (frame >= 0) {
                Found(frame, std::string("dummy ") + dummy.frame);
                result_.destroyed[static_cast<size_t>(frame)] = true;
                MarkBelow(frame, result_.detached);
            }
        }
        int slot = 0;
        for (int extra = 1; vehicle::HasExtras(class_) && extra <= kExtraCount; ++extra) {
            const int frame = FindByName("extra" + std::to_string(extra));
            if (frame >= 0) {
                Found(frame, "extra " + std::to_string(++slot));
                result_.detached[static_cast<size_t>(frame)] = true;
                MarkBelow(frame, result_.detached);
            }
        }
        for (const vehicle::UpgradeMountEntry& mount : vehicle::UpgradeMounts(class_)) {
            const int frame = FindByName(mount.frame);
            if (frame >= 0) {
                Found(frame, std::string("mount ") + mount.frame);
            }
        }
        Collapse();
        NameTheRest();
        PlaceAtomics();
        return result_;
    }

private:
    bool Gone(int frame) const {
        return result_.destroyed[static_cast<size_t>(frame)] ||
               result_.detached[static_cast<size_t>(frame)];
    }

    void Found(int frame, const std::string& key) {
        result_.keys[static_cast<size_t>(frame)] = key;
        result_.found[static_cast<size_t>(frame)] = true;
    }

    // The frames below the root in search order, frames out of the hierarchy
    // and their subtrees left out.
    std::vector<int> SearchOrder() const {
        std::vector<int> order;
        std::vector<int> pending;
        for (size_t i = 0; i < clump_.frames.size(); ++i) {
            if (clump_.frames[i].parent < 0) {
                pending.insert(pending.end(), children_[i].rbegin(), children_[i].rend());
            }
        }
        while (!pending.empty()) {
            const int frame = pending.back();
            pending.pop_back();
            if (Gone(frame)) {
                continue;
            }
            order.push_back(frame);
            const std::vector<int>& below = children_[static_cast<size_t>(frame)];
            pending.insert(pending.end(), below.rbegin(), below.rend());
        }
        return order;
    }

    // CClumpModelInfo::FindFrameFromNameWithoutIdCB (0x4C52F0).
    int FindByName(const std::string& name) const {
        for (const int frame : SearchOrder()) {
            if (ids_[static_cast<size_t>(frame)] == 0 &&
                _stricmp(clump_.frames[static_cast<size_t>(frame)].name.c_str(), name.c_str()) ==
                    0) {
                return frame;
            }
        }
        return -1;
    }

    int FindById(int id) const {
        for (const int frame : SearchOrder()) {
            if (ids_[static_cast<size_t>(frame)] == id) {
                return frame;
            }
        }
        return -1;
    }

    void MarkBelow(int frame, std::vector<bool>& marks) const {
        for (const int child : children_[static_cast<size_t>(frame)]) {
            marks[static_cast<size_t>(child)] = true;
            MarkBelow(child, marks);
        }
    }

    bool HasAtomic(int frame) const {
        for (const EngineAtomic& atomic : clump_.atomics) {
            if (atomic.frame == frame) {
                return true;
            }
        }
        return false;
    }

    // The main wheel's atomic is the first one down its first-child chain;
    // without one the wheel is not collapsed.
    bool MainWheelHasAtomic(int frame) const {
        while (frame >= 0 && !HasAtomic(frame)) {
            const std::vector<int>& below = children_[static_cast<size_t>(frame)];
            frame = below.empty() ? -1 : below.front();
        }
        return frame >= 0;
    }

    // CVehicleModelInfo::CollapseFramesCB destroys every frame below a
    // damageable part and below the main wheel, after moving its atomics to
    // the part frame.
    void Collapse() {
        for (const vehicle::PivotEntry& part : vehicle::Pivots(class_)) {
            const int frame = part.id != 0 ? FindById(part.id) : -1;
            if (frame >= 0 && (part.damageable || (part.mainWheel && MainWheelHasAtomic(frame)))) {
                std::vector<bool> below(clump_.frames.size(), false);
                MarkBelow(frame, below);
                for (size_t i = 0; i < below.size(); ++i) {
                    if (below[i] && !Gone(static_cast<int>(i))) {
                        result_.destroyed[i] = true;
                        collapsedInto_[static_cast<int>(i)] = frame;
                    }
                }
            }
        }
    }

    // Frames no table search found pair by the name the loader's rules give
    // them, and among equal names by rank in the search order of the tree.
    void NameTheRest() {
        std::vector<int> pending;
        for (size_t i = clump_.frames.size(); i-- > 0;) {
            if (clump_.frames[i].parent < 0) {
                result_.keys[i] = "(root)";
                pending.push_back(static_cast<int>(i));
            }
        }
        std::map<std::string, int> seen;
        while (!pending.empty()) {
            const int frame = pending.back();
            pending.pop_back();
            const std::vector<int>& below = children_[static_cast<size_t>(frame)];
            pending.insert(pending.end(), below.rbegin(), below.rend());
            std::string& key = result_.keys[static_cast<size_t>(frame)];
            if (!key.empty()) {
                continue;
            }
            const std::string name = RuleName(clump_.frames[static_cast<size_t>(frame)].name);
            const int rank = ++seen[name];
            key = rank == 1 ? name : name + "#" + std::to_string(rank);
        }
    }

    void PlaceAtomics() {
        for (const EngineAtomic& atomic : clump_.atomics) {
            const auto collapsed = collapsedInto_.find(atomic.frame);
            result_.atomicFrames.push_back(collapsed != collapsedInto_.end() ? collapsed->second
                                                                             : atomic.frame);
        }
    }

    const EngineClump& clump_;
    vehicle::VehicleClass class_;
    std::vector<std::vector<int>> children_;
    std::vector<int> ids_;
    std::map<int, int> collapsedInto_;
    VehicleSetup result_;
};

}

VehicleSetup SetUpVehicle(const EngineClump& clump, vehicle::VehicleClass vehicleClass) {
    return Setup(clump, vehicleClass).Run();
}

uint32_t RenderNameTests(const std::string& name, vehicle::VehicleClass vehicleClass) {
    uint32_t tests = 0;
    tests |= Contains(name, "_vlo") ? kLowDetail : 0;
    // HideDamagedAtomicCB tests "_ok" only on a name without "_dam".
    tests |= Contains(name, "_dam") ? kDamaged : (Contains(name, "_ok") ? kIntact : 0);
    if (vehicle::UsesAlphaPrefix(vehicleClass) && name.compare(0, 10, "windscreen") == 0) {
        tests |= kAlphaPrefix;
    }
    if (vehicleClass == vehicle::VehicleClass::kHeli) {
        tests |= name == "moving_rotor" ? kMainRotor : 0;
        tests |= name == "moving_rotor2" ? kTailRotor : 0;
    }
    if (vehicleClass == vehicle::VehicleClass::kBoat && name == "boat_hi") {
        tests |= kBoatHull;
    }
    return tests;
}

}
