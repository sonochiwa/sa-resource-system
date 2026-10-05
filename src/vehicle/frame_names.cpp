#include "vehicle/frame_names.h"

#include <cstring>

namespace vehicle {
namespace {

constexpr char kDummySuffix[] = "_dummy";
constexpr char kOkSuffix[] = "_ok";
constexpr char kDamagedSuffix[] = "_dam";
constexpr char kLowDetailSuffix[] = "_vlo";
constexpr char kAlphaPrefix[] = "windscreen";

bool EndsWith(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string AlphaFrameName(const std::string& name) {
    return HasAlphaPrefix(name) ? name : std::string(kAlphaPrefix) + "_" + name;
}

// The name followed by the suffixes of what the engine does not read from it.
std::string WithMissingSuffixes(const std::string& name, const std::string& state,
                                const std::string& lod) {
    std::string readState;
    std::string readLod;
    ReadStateAndLod(name, readState, readLod);
    return name + StateSuffix(readState.empty() ? state : "", readLod.empty() ? lod : "");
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

void ReadStateAndLod(const std::string& name, std::string& state, std::string& lod) {
    const bool damaged = name.find(kDamagedSuffix) != std::string::npos;
    state = damaged ? "damaged" : (name.find(kOkSuffix) != std::string::npos ? "ok" : "");
    lod = name.find(kLowDetailSuffix) != std::string::npos ? "vlo" : "";
}

std::string StateSuffix(const std::string& state, const std::string& lod) {
    const std::string suffix =
        state == "ok" ? kOkSuffix : (state == "damaged" ? kDamagedSuffix : "");
    return lod == "vlo" ? suffix + kLowDetailSuffix : suffix;
}

bool HasAlphaPrefix(const std::string& name) {
    return name.compare(0, std::strlen(kAlphaPrefix), kAlphaPrefix) == 0;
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
    const std::string base = model::StripBlenderSuffix(gltfName ? gltfName : "");
    name = WithMissingSuffixes(base, state, lod);
    std::string readState;
    std::string readLod;
    ReadStateAndLod(name, readState, readLod);
    if (readState != state || readLod != lod) {
        error = "frame name " + base + " holds _ok, _dam or _vlo, which the engine reads as " +
                "state '" + readState + "' and lod '" + readLod + "', but the node has state '" +
                state + "' and lod '" + lod + "'; set state and lod on the node to match, or " +
                "rename it";
        return false;
    }
    const bool misread =
        (!alpha && HasAlphaPrefix(base)) || IsTableName(vehicleClass, name);
    name = alpha ? AlphaFrameName(name) : (misread ? kDistinctPrefix + name : name);
    return model::CheckFrameName(name, error);
}

std::string VanillaNodeName(const std::string& frame, const std::string& state,
                            const std::string& lod) {
    const std::string suffix = StateSuffix(state, lod);
    if (!EndsWith(frame, suffix)) {
        return frame;
    }
    const std::string stripped = frame.substr(0, frame.size() - suffix.size());
    return WithMissingSuffixes(stripped, state, lod) == frame ? stripped : frame;
}

}  // namespace vehicle
