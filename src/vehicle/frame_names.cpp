#include "vehicle/frame_names.h"

#include <cstring>

namespace vehicle {
namespace {

constexpr char kDummySuffix[] = "_dummy";
constexpr char kOkSuffix[] = "_ok";
// The prefix the default and heli render callbacks test with strncmp.
constexpr char kAlphaPrefix[] = "windscreen";
// Put in front of a role-less name the engine would take for a table name or
// a render prefix; it keeps the name its own and does not depend on the node's
// place in the glb.
constexpr char kDistinctPrefix[] = "~";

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

// CVehicleModelInfo::SetAtomicRendererCB_Heli gives atomics on frames named
// toprotor... and rearrotor... the rotor render callbacks.
bool HasRotorPrefix(const std::string& name, VehicleClass vehicleClass) {
    const bool heli = vehicleClass == VehicleClass::kHeli || vehicleClass == VehicleClass::kRcHeli;
    return heli && (StartsWith(name, "toprotor") || StartsWith(name, "rearrotor"));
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

std::string AlphaFrameName(const std::string& name) {
    return StartsWith(name, kAlphaPrefix) ? name : std::string(kAlphaPrefix) + "_" + name;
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

bool MemberFrameName(const PivotEntry& pivot, const std::string& state, const std::string& lod,
                     bool alpha, std::string& name, std::string& error) {
    const std::string suffix = StateSuffix(state, lod);
    if (suffix.empty()) {
        name = pivot.meshFrame ? pivot.meshFrame : pivot.frame;
    } else if (state == "ok" && lod.empty() && EndsWith(pivot.frame, kOkSuffix)) {
        name = pivot.frame;
    } else {
        name = PivotStem(pivot) + suffix;
    }
    name = alpha ? AlphaFrameName(name) : name;
    return model::CheckFrameName(name, error);
}

bool RolelessFrameName(const char* gltfName, const std::string& state, const std::string& lod,
                       bool alpha, VehicleClass vehicleClass, std::string& name,
                       std::string& error) {
    const std::string base = StripBlenderSuffix(gltfName);
    for (const char* convention : {"_ok", "_dam", "_vlo"}) {
        if (base.find(convention) != std::string::npos) {
            error = "frame name " + base + " holds " + convention +
                    ", which the engine reads as a damage state or low detail; set state or "
                    "lod on the node instead";
            return false;
        }
    }
    name = base + StateSuffix(state, lod);
    const bool misread = (!alpha && StartsWith(base, kAlphaPrefix)) ||
                         HasRotorPrefix(base, vehicleClass) || IsTableName(name, vehicleClass);
    name = alpha ? AlphaFrameName(name) : (misread ? kDistinctPrefix + name : name);
    return model::CheckFrameName(name, error);
}

}  // namespace vehicle
