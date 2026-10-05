#include "vehicle/vehicle_classes.h"

#include <cstring>
#include <initializer_list>
#include <vector>

// Frame names, IDs and damageable flags follow the exe's ms_vehicleDescs
// tables (0x8A7740); roles and sides are the names the format gives them.
namespace vehicle {
namespace {

using PivotList = std::vector<PivotEntry>;

struct ClassName {
    VehicleClass vehicleClass;
    const char* ideType;
    const char* vehicleType;
};

constexpr ClassName kClassNames[] = {
    {VehicleClass::kAutomobile, "car", "automobile"},
    {VehicleClass::kMonsterTruck, "mtruck", "monsterTruck"},
    {VehicleClass::kQuad, "quad", "quad"},
    {VehicleClass::kHeli, "heli", "heli"},
    {VehicleClass::kPlane, "plane", "plane"},
    {VehicleClass::kBoat, "boat", "boat"},
    {VehicleClass::kTrain, "train", "train"},
    {VehicleClass::kRcHeli, "f_heli", "rcHeli"},
    {VehicleClass::kRcPlane, "f_plane", "rcPlane"},
    {VehicleClass::kBike, "bike", "bike"},
    {VehicleClass::kBmx, "bmx", "bmx"},
    {VehicleClass::kTrailer, "trailer", "trailer"},
};

// IDs 1-11 of the automobile table; monster trucks, quads, helis, planes and
// trailers repeat them.
const PivotList kChassisWheelsDoors = {
    {"chassis", "chassis", "", 0, "", 1, false, false, nullptr},
    {"wheel_rf_dummy", "wheel", "rf", 0, "", 2, false, true, "wheel"},
    {"wheel_rm_dummy", "wheel", "rm", 0, "", 3, false, false, nullptr},
    {"wheel_rb_dummy", "wheel", "rr", 0, "", 4, false, false, nullptr},
    {"wheel_lf_dummy", "wheel", "lf", 0, "", 5, false, false, nullptr},
    {"wheel_lm_dummy", "wheel", "lm", 0, "", 6, false, false, nullptr},
    {"wheel_lb_dummy", "wheel", "lr", 0, "", 7, false, false, nullptr},
    {"door_rf_dummy", "door", "rf", 0, "", 8, true, false, nullptr},
    {"door_rr_dummy", "door", "rr", 0, "", 9, true, false, nullptr},
    {"door_lf_dummy", "door", "lf", 0, "", 10, true, false, nullptr},
    {"door_lr_dummy", "door", "lr", 0, "", 11, true, false, nullptr},
};

// IDs 12-18 of the automobile table, shared with monster trucks and trailers.
const PivotList kBodyPanels = {
    {"bump_front_dummy", "bumper", "front", 0, "", 12, true, false, nullptr},
    {"bump_rear_dummy", "bumper", "rear", 0, "", 13, true, false, nullptr},
    {"wing_rf_dummy", "wing", "rf", 0, "", 14, true, false, nullptr},
    {"wing_lf_dummy", "wing", "lf", 0, "", 15, true, false, nullptr},
    {"bonnet_dummy", "bonnet", "", 0, "", 16, true, false, nullptr},
    {"boot_dummy", "boot", "", 0, "", 17, true, false, nullptr},
    {"windscreen_dummy", "windscreen", "", 0, "", 18, true, false, nullptr},
};

PivotList Join(std::initializer_list<PivotList> parts) {
    PivotList result;
    for (const PivotList& part : parts) {
        result.insert(result.end(), part.begin(), part.end());
    }
    return result;
}

const PivotList kAutomobile = Join({kChassisWheelsDoors, kBodyPanels, {
    {"exhaust_ok", "exhaust", "", 0, "", 19, true, false, nullptr},
    {"misc_a", "misc", "", 1, "", 20, false, false, nullptr},
    {"misc_b", "misc", "", 2, "", 21, false, false, nullptr},
    {"misc_c", "misc", "", 3, "", 22, false, false, nullptr},
    {"misc_d", "misc", "", 4, "", 23, false, false, nullptr},
    {"misc_e", "misc", "", 5, "", 24, false, false, nullptr},
}});

const PivotList kMonsterTruck = Join({kChassisWheelsDoors, kBodyPanels, {
    {"transmission_f", "transmission", "front", 0, "", 19, false, false, nullptr},
    {"transmission_r", "transmission", "rear", 0, "", 20, false, false, nullptr},
    {"loadbay", "loadbay", "", 0, "", 21, true, false, nullptr},
    {"misc_a", "misc", "", 1, "", 22, true, false, nullptr},
}});

const PivotList kQuad = Join({kChassisWheelsDoors, {
    {"body_front_dummy", "body", "front", 0, "", 12, true, false, nullptr},
    {"body_rear_dummy", "body", "rear", 0, "", 13, true, false, nullptr},
    {"suspension_rf", "suspension", "rf", 0, "", 14, true, false, nullptr},
    {"suspension_lf", "suspension", "lf", 0, "", 15, true, false, nullptr},
    {"rear_axle", "rearAxle", "", 0, "", 16, true, false, nullptr},
    {"handlebars", "handlebars", "", 0, "", 17, true, false, nullptr},
    {"misc_a", "misc", "", 1, "", 18, true, false, nullptr},
    {"misc_b", "misc", "", 2, "", 19, true, false, nullptr},
}});

const PivotList kHeli = Join({kChassisWheelsDoors, {
    {"static_rotor", "mainRotor", "", 0, "static", 12, true, false, nullptr},
    {"moving_rotor", "mainRotor", "", 0, "moving", 13, true, false, nullptr},
    {"static_rotor2", "tailRotor", "", 0, "static", 14, true, false, nullptr},
    {"moving_rotor2", "tailRotor", "", 0, "moving", 15, true, false, nullptr},
    {"rudder", "rudder", "", 0, "", 16, true, false, nullptr},
    {"elevators", "elevator", "", 0, "", 17, true, false, nullptr},
    {"misc_a", "misc", "", 1, "", 18, true, false, nullptr},
    {"misc_b", "misc", "", 2, "", 19, true, false, nullptr},
    {"misc_c", "misc", "", 3, "", 20, true, false, nullptr},
    {"misc_d", "misc", "", 4, "", 21, true, false, nullptr},
}});

const PivotList kPlane = Join({kChassisWheelsDoors, {
    {"static_prop", "propeller", "", 1, "static", 12, true, false, nullptr},
    {"moving_prop", "propeller", "", 1, "moving", 13, true, false, nullptr},
    {"static_prop2", "propeller", "", 2, "static", 14, true, false, nullptr},
    {"moving_prop2", "propeller", "", 2, "moving", 15, true, false, nullptr},
    {"rudder", "rudder", "", 0, "", 16, true, false, nullptr},
    {"elevator_l", "elevator", "left", 0, "", 17, true, false, nullptr},
    {"elevator_r", "elevator", "right", 0, "", 18, true, false, nullptr},
    {"aileron_l", "aileron", "left", 0, "", 19, true, false, nullptr},
    {"aileron_r", "aileron", "right", 0, "", 20, true, false, nullptr},
    {"gear_l", "gear", "left", 0, "", 21, false, false, nullptr},
    {"gear_r", "gear", "right", 0, "", 22, false, false, nullptr},
    {"misc_a", "misc", "", 1, "", 23, false, false, nullptr},
    {"misc_b", "misc", "", 2, "", 24, false, false, nullptr},
}});

const PivotList kBoat = {
    {"boat_moving_hi", "movingPart", "", 0, "", 1, false, false, nullptr},
    {"windscreen_hi_ok", "windscreen", "", 0, "", 2, false, false, nullptr},
    {"boat_rudder_hi", "rudder", "", 0, "", 3, false, false, nullptr},
    {"boat_flap_left", "flap", "left", 0, "", 4, false, false, nullptr},
    {"boat_flap_right", "flap", "right", 0, "", 5, false, false, nullptr},
    {"boat_rearflap_left", "rearFlap", "left", 0, "", 6, false, false, nullptr},
    {"boat_rearflap_right", "rearFlap", "right", 0, "", 7, false, false, nullptr},
    {"static_prop", "propeller", "", 1, "static", 8, false, false, nullptr},
    {"moving_prop", "propeller", "", 1, "moving", 9, false, false, nullptr},
    {"static_prop2", "propeller", "", 2, "static", 10, false, false, nullptr},
    {"moving_prop2", "propeller", "", 2, "moving", 11, false, false, nullptr},
    {"boat_hi", "hull", "", 0, "", 0, false, false, nullptr},
};

const PivotList kTrain = {
    {"door_lf_dummy", "door", "lf", 0, "", 1, true, false, nullptr},
    {"door_rf_dummy", "door", "rf", 0, "", 2, true, false, nullptr},
    {"wheel_rf1_dummy", "wheel", "rf", 1, "", 3, false, true, "wheel"},
    {"wheel_rf2_dummy", "wheel", "rf", 2, "", 4, false, false, nullptr},
    {"wheel_rf3_dummy", "wheel", "rf", 3, "", 5, false, false, nullptr},
    {"wheel_rb1_dummy", "wheel", "rr", 1, "", 6, false, false, nullptr},
    {"wheel_rb2_dummy", "wheel", "rr", 2, "", 7, false, false, nullptr},
    {"wheel_rb3_dummy", "wheel", "rr", 3, "", 8, false, false, nullptr},
    {"wheel_lf1_dummy", "wheel", "lf", 1, "", 9, false, false, nullptr},
    {"wheel_lf2_dummy", "wheel", "lf", 2, "", 10, false, false, nullptr},
    {"wheel_lf3_dummy", "wheel", "lf", 3, "", 11, false, false, nullptr},
    {"wheel_lb1_dummy", "wheel", "lr", 1, "", 12, false, false, nullptr},
    {"wheel_lb2_dummy", "wheel", "lr", 2, "", 13, false, false, nullptr},
    {"wheel_lb3_dummy", "wheel", "lr", 3, "", 14, false, false, nullptr},
    {"bogie_front", "bogie", "front", 0, "", 15, false, false, nullptr},
    {"bogie_rear", "bogie", "rear", 0, "", 16, false, false, nullptr},
    {"chassis", "chassis", "", 0, "", 0, false, false, nullptr},
};

const PivotList kBike = {
    {"chassis_dummy", "chassis", "", 0, "", 1, false, false, "chassis"},
    {"forks_front", "forks", "front", 0, "", 2, false, false, nullptr},
    {"forks_rear", "forks", "rear", 0, "", 3, false, false, nullptr},
    {"wheel_front", "wheel", "front", 0, "", 4, false, false, nullptr},
    {"wheel_rear", "wheel", "rear", 0, "", 5, false, false, nullptr},
    {"mudguard", "mudguard", "", 0, "", 6, false, false, nullptr},
    {"handlebars", "handlebars", "", 0, "", 7, false, false, nullptr},
    {"misc_a", "misc", "", 1, "", 8, false, false, nullptr},
    {"misc_b", "misc", "", 2, "", 9, false, false, nullptr},
};

const PivotList kBmx = {
    {"chassis_dummy", "chassis", "", 0, "", 1, false, false, "chassis"},
    {"forks_front", "forks", "front", 0, "", 2, false, false, nullptr},
    {"forks_rear", "forks", "rear", 0, "", 3, false, false, nullptr},
    {"wheel_front", "wheel", "front", 0, "", 4, false, false, nullptr},
    {"wheel_rear", "wheel", "rear", 0, "", 5, false, false, nullptr},
    {"handlebars", "handlebars", "", 0, "", 6, false, false, nullptr},
    {"chainset", "chainset", "", 0, "", 7, false, false, nullptr},
    {"pedal_r", "pedal", "right", 0, "", 8, false, false, nullptr},
    {"pedal_l", "pedal", "left", 0, "", 9, false, false, nullptr},
};

const PivotList kTrailer = Join({kChassisWheelsDoors, kBodyPanels, {
    {"exhaust_ok", "exhaust", "", 0, "", 19, true, false, nullptr},
    {"misc_a", "misc", "", 1, "", 20, true, false, nullptr},
    {"misc_b", "misc", "", 2, "", 21, true, false, nullptr},
    {"misc_c", "misc", "", 3, "", 22, true, false, nullptr},
}});

const PivotList kRcHeli = {
    {"chassis_dummy", "chassis", "", 0, "", 1, true, false, nullptr},
    {"toprotor", "mainRotor", "", 0, "", 2, false, false, nullptr},
    {"backrotor", "tailRotor", "", 0, "", 3, false, false, nullptr},
    {"tail", "tail", "", 0, "", 4, false, false, nullptr},
    {"topknot", "topknot", "", 0, "", 5, false, false, nullptr},
    {"skid_left", "skid", "left", 0, "", 6, false, false, nullptr},
    {"skid_right", "skid", "right", 0, "", 7, false, false, nullptr},
};

const PivotList kRcPlane = {
    {"wheel_front_dummy", "wheel", "front", 0, "", 2, false, false, nullptr},
    {"wheel_rear_dummy", "wheel", "rear", 0, "", 3, false, false, nullptr},
    {"propeller", "propeller", "", 0, "", 4, false, false, nullptr},
};

const std::vector<DummyEntry> kCommonDummies = {
    {"headlights", "headlights"},     {"taillights", "taillights"},
    {"headlights2", "headlights2"},   {"taillights2", "taillights2"},
    {"ped_frontseat", "pedFrontSeat"}, {"ped_backseat", "pedBackSeat"},
    {"exhaust", "exhaust"},           {"engine", "engine"},
    {"petrolcap", "petrolCap"},       {"hookup", "hookup"},
    {"ped_arm", "pedArm"},            {"miscpos_c", "miscPosC"},
    {"miscpos_d", "miscPosD"},        {"miscpos_a", "miscPosA"},
    {"miscpos_b", "miscPosB"},
};

const std::vector<DummyEntry> kPlaneDummies = {
    {"headlights", "headlights"},     {"taillights", "taillights"},
    {"headlights2", "headlights2"},   {"taillights2", "taillights2"},
    {"ped_frontseat", "pedFrontSeat"}, {"ped_backseat", "pedBackSeat"},
    {"exhaust", "exhaust"},           {"engine", "engine"},
    {"petrolcap", "petrolCap"},       {"aileron_pos", "aileronPos"},
    {"elevator_pos", "elevatorPos"},  {"rudder_pos", "rudderPos"},
    {"wingtip_pos", "wingtipPos"},    {"miscpos_a", "miscPosA"},
    {"miscpos_b", "miscPosB"},
};

const std::vector<DummyEntry> kBikeDummies = {
    {"headlights", "headlights"},     {"taillights", "taillights"},
    {"headlights2", "headlights2"},   {"taillights2", "taillights2"},
    {"ped_frontseat", "pedFrontSeat"}, {"ped_backseat", "pedBackSeat"},
    {"exhaust", "exhaust"},           {"engine", "engine"},
    {"petrolcap", "petrolCap"},       {"hookup", "hookup"},
    {"bargrip", "barGrip"},           {"miscpos_a", "miscPosA"},
    {"miscpos_b", "miscPosB"},
};

const std::vector<DummyEntry> kTrainDummies = {
    {"headlights", "headlights"},       {"taillights", "taillights"},
    {"headlights2", "headlights2"},     {"taillights2", "taillights2"},
    {"ped_frontseat", "pedFrontSeat"},   {"ped_backseat", "pedBackSeat"},
    {"exhaust", "exhaust"},             {"engine", "engine"},
    {"ped_left_entry", "pedLeftEntry"}, {"ped_mid_entry", "pedMidEntry"},
    {"ped_right_entry", "pedRightEntry"},
};

const std::vector<DummyEntry> kBoatDummies = {{"ped_frontseat", "pedFrontSeat"}};

const std::vector<DummyEntry> kRcPlaneDummies = {
    {"light_tailplane", "lightTailplane"},
    {"light_left", "lightLeft"},
    {"light_right", "lightRight"},
};

const std::vector<UpgradeMountEntry> kAutomobileMounts = {
    {"ug_bonnet", "bonnet", false},            {"ug_bonnet_left", "bonnetLeft", false},
    {"ug_bonnet_right", "bonnetRight", false}, {"ug_bonnet_dam", "bonnet", true},
    {"ug_bonnet_left_dam", "bonnetLeft", true}, {"ug_bonnet_right_dam", "bonnetRight", true},
    {"ug_spoiler", "spoiler", false},          {"ug_spoiler_dam", "spoiler", true},
    {"ug_wing_left", "wingLeft", false},       {"ug_wing_right", "wingRight", false},
    {"ug_frontbullbar", "frontBullbar", false}, {"ug_backbullbar", "backBullbar", false},
    {"ug_lights", "lights", false},            {"ug_lights_dam", "lights", true},
    {"ug_roof", "roof", false},                {"ug_nitro", "nitro", false},
};

template <typename T>
Table<T> TableOf(const std::vector<T>& entries) {
    return Table<T>{entries.data(), entries.size()};
}

template <typename T>
const T* FindByFrame(Table<T> table, const std::string& frame) {
    for (const T& entry : table) {
        if (_stricmp(entry.frame, frame.c_str()) == 0) {
            return &entry;
        }
    }
    return nullptr;
}

}  // namespace

bool ClassFromIdeType(const std::string& ideType, VehicleClass& vehicleClass) {
    for (const ClassName& name : kClassNames) {
        if (_stricmp(ideType.c_str(), name.ideType) == 0) {
            vehicleClass = name.vehicleClass;
            return true;
        }
    }
    return false;
}

bool ClassFromVehicleType(const std::string& vehicleType, VehicleClass& vehicleClass) {
    for (const ClassName& name : kClassNames) {
        if (vehicleType == name.vehicleType) {
            vehicleClass = name.vehicleClass;
            return true;
        }
    }
    return false;
}

const char* VehicleTypeName(VehicleClass vehicleClass) {
    for (const ClassName& name : kClassNames) {
        if (name.vehicleClass == vehicleClass) {
            return name.vehicleType;
        }
    }
    return kClassNames[0].vehicleType;
}

Table<PivotEntry> Pivots(VehicleClass vehicleClass) {
    switch (vehicleClass) {
    case VehicleClass::kAutomobile: return TableOf(kAutomobile);
    case VehicleClass::kMonsterTruck: return TableOf(kMonsterTruck);
    case VehicleClass::kQuad: return TableOf(kQuad);
    case VehicleClass::kHeli: return TableOf(kHeli);
    case VehicleClass::kPlane: return TableOf(kPlane);
    case VehicleClass::kBoat: return TableOf(kBoat);
    case VehicleClass::kTrain: return TableOf(kTrain);
    case VehicleClass::kRcHeli: return TableOf(kRcHeli);
    case VehicleClass::kRcPlane: return TableOf(kRcPlane);
    case VehicleClass::kBike: return TableOf(kBike);
    case VehicleClass::kBmx: return TableOf(kBmx);
    case VehicleClass::kTrailer: return TableOf(kTrailer);
    }
    return TableOf(kAutomobile);
}

Table<DummyEntry> Dummies(VehicleClass vehicleClass) {
    static const std::vector<DummyEntry> kNone;
    switch (vehicleClass) {
    case VehicleClass::kPlane: return TableOf(kPlaneDummies);
    case VehicleClass::kBike:
    case VehicleClass::kBmx: return TableOf(kBikeDummies);
    case VehicleClass::kTrain: return TableOf(kTrainDummies);
    case VehicleClass::kBoat: return TableOf(kBoatDummies);
    case VehicleClass::kRcPlane: return TableOf(kRcPlaneDummies);
    case VehicleClass::kRcHeli: return TableOf(kNone);
    default: return TableOf(kCommonDummies);
    }
}

Table<UpgradeMountEntry> UpgradeMounts(VehicleClass vehicleClass) {
    static const std::vector<UpgradeMountEntry> kNone;
    return TableOf(vehicleClass == VehicleClass::kAutomobile ? kAutomobileMounts : kNone);
}

bool HasExtras(VehicleClass vehicleClass) {
    return vehicleClass != VehicleClass::kTrain && vehicleClass != VehicleClass::kRcHeli &&
           vehicleClass != VehicleClass::kRcPlane;
}

bool ExtrasUnderRoot(VehicleClass vehicleClass) {
    return vehicleClass == VehicleClass::kBoat || vehicleClass == VehicleClass::kTrain ||
           vehicleClass == VehicleClass::kRcHeli || vehicleClass == VehicleClass::kRcPlane ||
           vehicleClass == VehicleClass::kTrailer;
}

bool UsesAlphaPrefix(VehicleClass vehicleClass) {
    return vehicleClass != VehicleClass::kPlane && vehicleClass != VehicleClass::kRcPlane &&
           vehicleClass != VehicleClass::kBoat && vehicleClass != VehicleClass::kTrain;
}

const PivotEntry* FindPivotByFrame(VehicleClass vehicleClass, const std::string& frame) {
    return FindByFrame(Pivots(vehicleClass), frame);
}

const DummyEntry* FindDummyByFrame(VehicleClass vehicleClass, const std::string& frame) {
    return FindByFrame(Dummies(vehicleClass), frame);
}

const UpgradeMountEntry* FindUpgradeMountByFrame(VehicleClass vehicleClass,
                                                 const std::string& frame) {
    return FindByFrame(UpgradeMounts(vehicleClass), frame);
}

int ExtraNumber(const std::string& frame) {
    return frame.size() == 6 && _strnicmp(frame.c_str(), "extra", 5) == 0 && frame[5] >= '1' &&
                   frame[5] <= '6'
               ? frame[5] - '0'
               : 0;
}

bool IsTableName(VehicleClass vehicleClass, const std::string& frame) {
    return FindPivotByFrame(vehicleClass, frame) || FindDummyByFrame(vehicleClass, frame) ||
           FindUpgradeMountByFrame(vehicleClass, frame) ||
           (HasExtras(vehicleClass) && ExtraNumber(frame) > 0);
}

}  // namespace vehicle
