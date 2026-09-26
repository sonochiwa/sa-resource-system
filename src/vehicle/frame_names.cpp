#include "vehicle/frame_names.h"

#include <cstring>

namespace vehicle {
namespace {

// Frame names hold at most 23 characters in the game's 24-byte field.
constexpr size_t kMaxFrameName = 23;
constexpr char kDummySuffix[] = "_dummy";
constexpr char kOkSuffix[] = "_ok";
// The prefix the default and heli render callbacks test with strncmp.
constexpr char kAlphaPrefix[] = "windscreen";

bool EndsWith(const std::string& text, const char* suffix) {
    const size_t length = std::strlen(suffix);
    return text.size() >= length && text.compare(text.size() - length, length, suffix) == 0;
}

// strncmp, as the engine tests prefixes: case-sensitive.
bool StartsWith(const std::string& text, const char* prefix) {
    return text.compare(0, std::strlen(prefix), prefix) == 0;
}

bool SameText(const char* a, const std::string& b) {
    return _stricmp(a, b.c_str()) == 0;
}

// The frame search of the engine compares case-insensitively.
bool IsTableName(const std::string& name, VehicleClass vehicleClass) {
    for (const PivotEntry& entry : Pivots(vehicleClass)) {
        if (SameText(entry.frame, name)) {
            return true;
        }
    }
    for (const DummyEntry& entry : Dummies(vehicleClass)) {
        if (SameText(entry.frame, name)) {
            return true;
        }
    }
    for (const UpgradeMountEntry& entry : UpgradeMounts(vehicleClass)) {
        if (SameText(entry.frame, name)) {
            return true;
        }
    }
    return HasExtras(vehicleClass) && name.size() == 6 &&
           _strnicmp(name.c_str(), "extra", 5) == 0 && name[5] >= '1' && name[5] <= '6';
}

std::string PivotStem(const PivotEntry& pivot) {
    std::string stem = pivot.frame;
    if (EndsWith(stem, kDummySuffix)) {
        stem.erase(stem.size() - std::strlen(kDummySuffix));
    } else if (EndsWith(stem, kOkSuffix)) {
        stem.erase(stem.size() - std::strlen(kOkSuffix));
    }
    return stem;
}

std::string AlphaFrameName(const std::string& name, const std::string& suffix, size_t node) {
    if (StartsWith(name, kAlphaPrefix)) {
        return name;
    }
    const std::string prefixed = std::string(kAlphaPrefix) + "_" + name;
    return prefixed.size() <= kMaxFrameName
               ? prefixed
               : std::string(kAlphaPrefix) + "_n" + std::to_string(node) + suffix;
}

std::string StripBlenderSuffix(const char* name) {
    return model::StripBlenderSuffix(name ? name : "");
}

}  // namespace

const PivotEntry* FindPivot(VehicleClass vehicleClass, const model::NodeExtras& extras) {
    for (const PivotEntry& entry : Pivots(vehicleClass)) {
        if (extras.role == entry.role && extras.side == entry.side &&
            extras.index == entry.index && extras.motion == entry.motion) {
            return &entry;
        }
    }
    return nullptr;
}

bool RoleFrameName(VehicleClass vehicleClass, const model::NodeExtras& extras, std::string& name) {
    if (extras.role == "dummy") {
        for (const DummyEntry& entry : Dummies(vehicleClass)) {
            if (extras.dummy == entry.dummy) {
                name = entry.frame;
                return true;
            }
        }
        return false;
    }
    if (extras.role == "upgradeMount") {
        const bool damaged = extras.state == "damaged";
        for (const UpgradeMountEntry& entry : UpgradeMounts(vehicleClass)) {
            if (extras.upgradeSlot == entry.slot && damaged == entry.damaged) {
                name = entry.frame;
                return true;
            }
        }
        return false;
    }
    if (extras.role == "extra") {
        name = "extra" + std::to_string(extras.index);
        return HasExtras(vehicleClass) && extras.index >= 1 && extras.index <= 6;
    }
    const PivotEntry* pivot = FindPivot(vehicleClass, extras);
    name = pivot ? pivot->frame : "";
    return pivot != nullptr;
}

std::string StateSuffix(const std::string& state, const std::string& lod) {
    const std::string suffix = state == "ok" ? "_ok" : (state == "damaged" ? "_dam" : "");
    return lod == "vlo" ? suffix + "_vlo" : suffix;
}

std::string MemberFrameName(const PivotEntry& pivot, const std::string& state,
                            const std::string& lod, bool alpha, size_t pivotNode) {
    const std::string suffix = StateSuffix(state, lod);
    std::string name;
    if (suffix.empty()) {
        name = pivot.meshFrame ? pivot.meshFrame : pivot.frame;
    } else if (state == "ok" && lod.empty() && EndsWith(pivot.frame, kOkSuffix)) {
        name = pivot.frame;
    } else {
        name = PivotStem(pivot) + suffix;
    }
    return alpha ? AlphaFrameName(name, suffix, pivotNode) : name;
}

std::string RolelessFrameName(const char* gltfName, const std::string& state,
                              const std::string& lod, bool alpha, size_t node,
                              VehicleClass vehicleClass) {
    static const char* const kReserved[] = {"_ok", "_dam", "_vlo", "_l0", "_L0", "_nt", "_dy"};
    static const char* const kPrefixes[] = {"toprotor", "rearrotor", "remap"};
    const std::string base = StripBlenderSuffix(gltfName);
    bool reserved = base.empty() || (!alpha && StartsWith(base, kAlphaPrefix));
    for (const char* part : kReserved) {
        reserved = reserved || base.find(part) != std::string::npos;
    }
    for (const char* prefix : kPrefixes) {
        reserved = reserved || StartsWith(base, prefix);
    }
    const std::string suffix = StateSuffix(state, lod);
    const std::string numbered = "node" + std::to_string(node);
    std::string name = (reserved ? numbered : base) + suffix;
    if (name.size() > kMaxFrameName || IsTableName(name, vehicleClass)) {
        name = numbered + suffix;
    }
    return alpha ? AlphaFrameName(name, suffix, node) : name;
}

}  // namespace vehicle
