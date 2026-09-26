#include "converter/convert/vehicle_roles.h"

#include "converter/ascii_text.h"

namespace convert {

namespace {

struct ClassName {
    VehicleClass vehicleClass;
    const char* ideType;
    const char* manifestType;
};

constexpr ClassName kClassNames[] = {
    {VehicleClass::Automobile, "car", "automobile"},
    {VehicleClass::MonsterTruck, "mtruck", "monsterTruck"},
    {VehicleClass::Quad, "quad", "quad"},
    {VehicleClass::Heli, "heli", "heli"},
    {VehicleClass::Plane, "plane", "plane"},
    {VehicleClass::Boat, "boat", "boat"},
    {VehicleClass::Train, "train", "train"},
    {VehicleClass::RcHeli, "f_heli", "rcHeli"},
    {VehicleClass::RcPlane, "f_plane", "rcPlane"},
    {VehicleClass::Bike, "bike", "bike"},
    {VehicleClass::Bmx, "bmx", "bmx"},
    {VehicleClass::Trailer, "trailer", "trailer"},
};

// Frame names hold at most 23 characters in the game's 24-byte field.
constexpr size_t kMaxFrameName = 23;
constexpr const char* kDummySuffix = "_dummy";
constexpr const char* kOkSuffix = "_ok";
constexpr const char* kAlphaPrefix = "windscreen";

bool EndsWith(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// strncmp as the engine tests prefixes: case-sensitive.
bool StartsWith(const std::string& text, const std::string& prefix) {
    return text.compare(0, prefix.size(), prefix) == 0;
}

// The windscreen prefix the default and heli render callbacks test.
std::string AlphaFrameName(const std::string& name, const std::string& suffix, int node) {
    if (StartsWith(name, kAlphaPrefix)) {
        return name;
    }
    const std::string prefixed = std::string(kAlphaPrefix) + "_" + name;
    return prefixed.size() <= kMaxFrameName
               ? prefixed
               : std::string(kAlphaPrefix) + "_n" + std::to_string(node) + suffix;
}

bool SameName(const char* tableName, const std::string& frame) {
    return ToLowerAscii(frame) == tableName;
}

bool IsClassTableName(const std::string& name, VehicleClass vehicleClass) {
    return FindPivotByFrame(vehicleClass, name) != nullptr ||
           FindDummyByFrame(vehicleClass, name) != nullptr ||
           FindUpgradeMountByFrame(vehicleClass, name) != nullptr ||
           (HasExtras(vehicleClass) && ExtraNumber(name) > 0);
}

}

bool VehicleClassFromIdeType(const std::string& ideType, VehicleClass& vehicleClass) {
    const std::string lower = ToLowerAscii(ideType);
    for (const ClassName& name : kClassNames) {
        if (lower == name.ideType) {
            vehicleClass = name.vehicleClass;
            return true;
        }
    }
    return false;
}

bool VehicleClassFromManifest(const std::string& vehicleType, VehicleClass& vehicleClass) {
    for (const ClassName& name : kClassNames) {
        if (vehicleType == name.manifestType) {
            vehicleClass = name.vehicleClass;
            return true;
        }
    }
    return false;
}

const char* ManifestVehicleType(VehicleClass vehicleClass) {
    for (const ClassName& name : kClassNames) {
        if (name.vehicleClass == vehicleClass) {
            return name.manifestType;
        }
    }
    return "automobile";
}

const PivotEntry* FindPivotByFrame(VehicleClass vehicleClass, const std::string& frame) {
    for (const PivotEntry& entry : PivotTable(vehicleClass)) {
        if (SameName(entry.frame, frame)) {
            return &entry;
        }
    }
    return nullptr;
}

const PivotEntry* FindPivotByRole(VehicleClass vehicleClass, const PartRole& part) {
    for (const PivotEntry& entry : PivotTable(vehicleClass)) {
        if (part.role == entry.role && part.side == entry.side && part.index == entry.index &&
            part.motion == entry.motion) {
            return &entry;
        }
    }
    return nullptr;
}

const DummyEntry* FindDummyByFrame(VehicleClass vehicleClass, const std::string& frame) {
    for (const DummyEntry& entry : DummyTable(vehicleClass)) {
        if (SameName(entry.frame, frame)) {
            return &entry;
        }
    }
    return nullptr;
}

const UpgradeMountEntry* FindUpgradeMountByFrame(VehicleClass vehicleClass,
                                                 const std::string& frame) {
    for (const UpgradeMountEntry& entry : UpgradeMountTable(vehicleClass)) {
        if (SameName(entry.frame, frame)) {
            return &entry;
        }
    }
    return nullptr;
}

int ExtraNumber(const std::string& frame) {
    const std::string lower = ToLowerAscii(frame);
    if (lower.size() == 6 && lower.compare(0, 5, "extra") == 0 && lower[5] >= '1' &&
        lower[5] <= '6') {
        return lower[5] - '0';
    }
    return 0;
}

std::string PivotStem(const PivotEntry& pivot) {
    const std::string frame = pivot.frame;
    if (EndsWith(frame, kDummySuffix)) {
        return frame.substr(0, frame.size() - std::string(kDummySuffix).size());
    }
    if (EndsWith(frame, kOkSuffix)) {
        return frame.substr(0, frame.size() - std::string(kOkSuffix).size());
    }
    return frame;
}

std::string StateSuffix(const std::string& state, const std::string& lod) {
    std::string suffix = state == "ok" ? "_ok" : (state == "damaged" ? "_dam" : "");
    return lod == "vlo" ? suffix + "_vlo" : suffix;
}

bool FrameNameForRole(VehicleClass vehicleClass, const PartRole& part, std::string& name,
                      std::string& error) {
    if (part.role == "dummy") {
        for (const DummyEntry& entry : DummyTable(vehicleClass)) {
            if (part.dummy == entry.dummy) {
                name = entry.frame;
                return true;
            }
        }
        error = "dummy '" + part.dummy + "' is not in the class table";
        return false;
    }
    if (part.role == "upgradeMount") {
        for (const UpgradeMountEntry& entry : UpgradeMountTable(vehicleClass)) {
            if (part.upgradeSlot == entry.slot && (part.state == "damaged") == entry.damaged) {
                name = entry.frame;
                return true;
            }
        }
        error = "upgrade mount '" + part.upgradeSlot + "' is not in the class table";
        return false;
    }
    if (part.role == "extra") {
        if (!HasExtras(vehicleClass) || part.index < 1 || part.index > 6) {
            error = "extra index " + std::to_string(part.index) + " is not valid for the class";
            return false;
        }
        name = "extra" + std::to_string(part.index);
        return true;
    }
    const PivotEntry* pivot = FindPivotByRole(vehicleClass, part);
    if (pivot == nullptr) {
        error = "role '" + part.role + "' side '" + part.side + "' index " +
                std::to_string(part.index) + " motion '" + part.motion +
                "' is not in the class table";
        return false;
    }
    name = pivot->frame;
    return true;
}

std::string MemberFrameName(const PivotEntry& pivot, const std::string& state,
                            const std::string& lod, bool alpha, int pivotNode) {
    const std::string suffix = StateSuffix(state, lod);
    std::string name;
    if (suffix.empty()) {
        const bool meshFrame = pivot.meshFrame != nullptr &&
                               (pivot.mainWheel || std::string(pivot.role) == "chassis");
        name = meshFrame ? pivot.meshFrame : pivot.frame;
    } else if (state == "ok" && lod.empty() && EndsWith(pivot.frame, kOkSuffix)) {
        name = pivot.frame;
    } else {
        name = PivotStem(pivot) + suffix;
    }
    return alpha ? AlphaFrameName(name, suffix, pivotNode) : name;
}

std::string RolelessFrameName(const std::string& base, const std::string& state,
                              const std::string& lod, bool alpha, int node,
                              VehicleClass vehicleClass) {
    static const char* const kReserved[] = {"_ok", "_dam", "_vlo", "_l0", "_L0", "_nt", "_dy"};
    static const char* const kPrefixes[] = {"toprotor", "rearrotor", "remap"};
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
    if (name.size() > kMaxFrameName || IsClassTableName(name, vehicleClass)) {
        name = numbered + suffix;
    }
    return alpha ? AlphaFrameName(name, suffix, node) : name;
}

}
