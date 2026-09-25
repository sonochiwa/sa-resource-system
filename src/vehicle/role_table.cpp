#include "vehicle/role_table.h"

#include "model/extras.h"

#include <cstring>

namespace vehicle {
namespace {

constexpr size_t kMaxFrameNameLength = 23;

struct PartEntry {
    const char* role;
    const char* side;
    int index;
    const char* pivot;
};

// Automobile class table, format.md section 5.2. Rear wheels keep the
// vanilla "b" (back) spelling.
constexpr PartEntry kAutomobileParts[] = {
    {"chassis", "", 0, "chassis"},
    {"wheel", "rf", 0, "wheel_rf_dummy"},
    {"wheel", "rm", 0, "wheel_rm_dummy"},
    {"wheel", "rr", 0, "wheel_rb_dummy"},
    {"wheel", "lf", 0, "wheel_lf_dummy"},
    {"wheel", "lm", 0, "wheel_lm_dummy"},
    {"wheel", "lr", 0, "wheel_lb_dummy"},
    {"door", "rf", 0, "door_rf_dummy"},
    {"door", "rr", 0, "door_rr_dummy"},
    {"door", "lf", 0, "door_lf_dummy"},
    {"door", "lr", 0, "door_lr_dummy"},
    {"bumper", "front", 0, "bump_front_dummy"},
    {"bumper", "rear", 0, "bump_rear_dummy"},
    {"wing", "rf", 0, "wing_rf_dummy"},
    {"wing", "lf", 0, "wing_lf_dummy"},
    {"bonnet", "", 0, "bonnet_dummy"},
    {"boot", "", 0, "boot_dummy"},
    {"windscreen", "", 0, "windscreen_dummy"},
    {"exhaust", "", 0, "exhaust_ok"},
    {"misc", "", 1, "misc_a"},
    {"misc", "", 2, "misc_b"},
    {"misc", "", 3, "misc_c"},
    {"misc", "", 4, "misc_d"},
    {"misc", "", 5, "misc_e"},
};

struct NamePair {
    const char* key;
    const char* frame;
};

// The dummy slots of the common block, format.md section 5.3.
constexpr NamePair kDummies[] = {
    {"headlights", "headlights"},     {"taillights", "taillights"},
    {"headlights2", "headlights2"},   {"taillights2", "taillights2"},
    {"pedFrontSeat", "ped_frontseat"}, {"pedBackSeat", "ped_backseat"},
    {"exhaust", "exhaust"},           {"engine", "engine"},
    {"petrolCap", "petrolcap"},       {"hookup", "hookup"},
    {"pedArm", "ped_arm"},            {"miscPosA", "miscpos_a"},
    {"miscPosB", "miscpos_b"},        {"miscPosC", "miscpos_c"},
    {"miscPosD", "miscpos_d"},
};

// Upgrade mounts, format.md section 5.4. Mounts with a damaged variant list
// its frame second.
struct UpgradeEntry {
    const char* slot;
    const char* frame;
    const char* damagedFrame;
};

constexpr UpgradeEntry kUpgrades[] = {
    {"bonnet", "ug_bonnet", "ug_bonnet_dam"},
    {"bonnetLeft", "ug_bonnet_left", "ug_bonnet_left_dam"},
    {"bonnetRight", "ug_bonnet_right", "ug_bonnet_right_dam"},
    {"spoiler", "ug_spoiler", "ug_spoiler_dam"},
    {"lights", "ug_lights", "ug_lights_dam"},
    {"wingLeft", "ug_wing_left", nullptr},
    {"wingRight", "ug_wing_right", nullptr},
    {"frontBullbar", "ug_frontbullbar", nullptr},
    {"backBullbar", "ug_backbullbar", nullptr},
    {"roof", "ug_roof", nullptr},
    {"nitro", "ug_nitro", nullptr},
};

constexpr const char* kReservedSubstrings[] = {"_ok", "_dam", "_vlo", "_l0", "_L0", "_nt", "_dy"};
constexpr const char* kReservedPrefixes[] = {"windscreen", "toprotor", "rearrotor", "remap"};

bool IsTableName(const std::string& name) {
    auto same = [&name](const char* other) { return _stricmp(name.c_str(), other) == 0; };
    for (const PartEntry& entry : kAutomobileParts) {
        if (same(entry.pivot)) {
            return true;
        }
    }
    for (const NamePair& entry : kDummies) {
        if (same(entry.frame)) {
            return true;
        }
    }
    for (const UpgradeEntry& entry : kUpgrades) {
        if (same(entry.frame) || (entry.damagedFrame && same(entry.damagedFrame))) {
            return true;
        }
    }
    return same("wheel") || _strnicmp(name.c_str(), "extra", 5) == 0;
}

bool IsReserved(const std::string& name) {
    if (name.empty() || name.size() > kMaxFrameNameLength || IsTableName(name)) {
        return true;
    }
    for (const char* part : kReservedSubstrings) {
        if (name.find(part) != std::string::npos) {
            return true;
        }
    }
    for (const char* prefix : kReservedPrefixes) {
        if (name.compare(0, std::strlen(prefix), prefix) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool AutomobilePart(const std::string& role, const std::string& side, int index, PartName& part) {
    for (const PartEntry& entry : kAutomobileParts) {
        if (role != entry.role || side != entry.side || (entry.index != 0 && index != entry.index)) {
            continue;
        }
        part.pivot = entry.pivot;
        part.base = part.pivot;
        const size_t suffix = part.base.rfind("_dummy");
        if (suffix != std::string::npos && suffix + 6 == part.base.size()) {
            part.base.erase(suffix);
        } else if (role == "exhaust") {
            part.base = "exhaust";
        }
        part.wheel = role == "wheel";
        part.mainWheel = part.wheel && side == "rf";
        part.chassis = role == "chassis";
        return true;
    }
    return false;
}

bool DummyFrameName(const std::string& dummy, std::string& name) {
    for (const NamePair& entry : kDummies) {
        if (dummy == entry.key) {
            name = entry.frame;
            return true;
        }
    }
    return false;
}

bool UpgradeFrameName(const std::string& slot, bool damaged, std::string& name) {
    for (const UpgradeEntry& entry : kUpgrades) {
        if (slot != entry.slot) {
            continue;
        }
        if (damaged && !entry.damagedFrame) {
            return false;
        }
        name = damaged ? entry.damagedFrame : entry.frame;
        return true;
    }
    return false;
}

std::string LooseFrameName(const char* gltfName, size_t nodeIndex) {
    const std::string name = model::StripBlenderSuffix(gltfName ? gltfName : "");
    if (IsReserved(name)) {
        return "node" + std::to_string(nodeIndex);
    }
    return name;
}

}  // namespace vehicle
