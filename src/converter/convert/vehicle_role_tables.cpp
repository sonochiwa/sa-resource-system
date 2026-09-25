#include "converter/convert/vehicle_roles.h"

#include <initializer_list>

// Frame names, IDs and damageable flags follow the exe's ms_vehicleDescs
// tables (0x8A7740); roles and sides are the names the format gives them.
namespace convert {

namespace {

// IDs 1-11 of the automobile table; monster trucks, quads, helis, planes and
// trailers repeat them.
const std::vector<PivotEntry> kChassisWheelsDoors = {
    {"chassis", "chassis", "", 0, "", 1, false, false, nullptr},
    {"wheel_rf_dummy", "wheel", "rf", 0, "", 2, false, true, "wheel"},
    {"wheel_rm_dummy", "wheel", "rm", 0, "", 3, false, false, "wheel"},
    {"wheel_rb_dummy", "wheel", "rr", 0, "", 4, false, false, "wheel"},
    {"wheel_lf_dummy", "wheel", "lf", 0, "", 5, false, false, "wheel"},
    {"wheel_lm_dummy", "wheel", "lm", 0, "", 6, false, false, "wheel"},
    {"wheel_lb_dummy", "wheel", "lr", 0, "", 7, false, false, "wheel"},
    {"door_rf_dummy", "door", "rf", 0, "", 8, true, false, nullptr},
    {"door_rr_dummy", "door", "rr", 0, "", 9, true, false, nullptr},
    {"door_lf_dummy", "door", "lf", 0, "", 10, true, false, nullptr},
    {"door_lr_dummy", "door", "lr", 0, "", 11, true, false, nullptr},
};

// IDs 12-18 of the automobile table, shared with monster trucks and trailers.
const std::vector<PivotEntry> kBodyPanels = {
    {"bump_front_dummy", "bumper", "front", 0, "", 12, true, false, nullptr},
    {"bump_rear_dummy", "bumper", "rear", 0, "", 13, true, false, nullptr},
    {"wing_rf_dummy", "wing", "rf", 0, "", 14, true, false, nullptr},
    {"wing_lf_dummy", "wing", "lf", 0, "", 15, true, false, nullptr},
    {"bonnet_dummy", "bonnet", "", 0, "", 16, true, false, nullptr},
    {"boot_dummy", "boot", "", 0, "", 17, true, false, nullptr},
    {"windscreen_dummy", "windscreen", "", 0, "", 18, true, false, nullptr},
};

std::vector<PivotEntry> Join(std::initializer_list<std::vector<PivotEntry>> parts) {
    std::vector<PivotEntry> result;
    for (const std::vector<PivotEntry>& part : parts) {
        result.insert(result.end(), part.begin(), part.end());
    }
    return result;
}

const std::vector<PivotEntry> kAutomobile = Join({kChassisWheelsDoors, kBodyPanels, {
    {"exhaust_ok", "exhaust", "", 0, "", 19, true, false, nullptr},
    {"misc_a", "misc", "", 1, "", 20, false, false, nullptr},
    {"misc_b", "misc", "", 2, "", 21, false, false, nullptr},
    {"misc_c", "misc", "", 3, "", 22, false, false, nullptr},
    {"misc_d", "misc", "", 4, "", 23, false, false, nullptr},
    {"misc_e", "misc", "", 5, "", 24, false, false, nullptr},
}});

const std::vector<PivotEntry> kMonsterTruck = Join({kChassisWheelsDoors, kBodyPanels, {
    {"transmission_f", "transmission", "front", 0, "", 19, false, false, nullptr},
    {"transmission_r", "transmission", "rear", 0, "", 20, false, false, nullptr},
    {"loadbay", "loadbay", "", 0, "", 21, true, false, nullptr},
    {"misc_a", "misc", "", 1, "", 22, true, false, nullptr},
}});

const std::vector<PivotEntry> kQuad = Join({kChassisWheelsDoors, {
    {"body_front_dummy", "body", "front", 0, "", 12, true, false, nullptr},
    {"body_rear_dummy", "body", "rear", 0, "", 13, true, false, nullptr},
    {"suspension_rf", "suspension", "rf", 0, "", 14, true, false, nullptr},
    {"suspension_lf", "suspension", "lf", 0, "", 15, true, false, nullptr},
    {"rear_axle", "rearAxle", "", 0, "", 16, true, false, nullptr},
    {"handlebars", "handlebars", "", 0, "", 17, true, false, nullptr},
    {"misc_a", "misc", "", 1, "", 18, true, false, nullptr},
    {"misc_b", "misc", "", 2, "", 19, true, false, nullptr},
}});

const std::vector<PivotEntry> kHeli = Join({kChassisWheelsDoors, {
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

const std::vector<PivotEntry> kPlane = Join({kChassisWheelsDoors, {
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

const std::vector<PivotEntry> kBoat = {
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

const std::vector<PivotEntry> kTrain = {
    {"door_lf_dummy", "door", "lf", 0, "", 1, true, false, nullptr},
    {"door_rf_dummy", "door", "rf", 0, "", 2, true, false, nullptr},
    {"wheel_rf1_dummy", "wheel", "rf", 1, "", 3, false, true, "wheel"},
    {"wheel_rf2_dummy", "wheel", "rf", 2, "", 4, false, false, "wheel"},
    {"wheel_rf3_dummy", "wheel", "rf", 3, "", 5, false, false, "wheel"},
    {"wheel_rb1_dummy", "wheel", "rr", 1, "", 6, false, false, "wheel"},
    {"wheel_rb2_dummy", "wheel", "rr", 2, "", 7, false, false, "wheel"},
    {"wheel_rb3_dummy", "wheel", "rr", 3, "", 8, false, false, "wheel"},
    {"wheel_lf1_dummy", "wheel", "lf", 1, "", 9, false, false, "wheel"},
    {"wheel_lf2_dummy", "wheel", "lf", 2, "", 10, false, false, "wheel"},
    {"wheel_lf3_dummy", "wheel", "lf", 3, "", 11, false, false, "wheel"},
    {"wheel_lb1_dummy", "wheel", "lr", 1, "", 12, false, false, "wheel"},
    {"wheel_lb2_dummy", "wheel", "lr", 2, "", 13, false, false, "wheel"},
    {"wheel_lb3_dummy", "wheel", "lr", 3, "", 14, false, false, "wheel"},
    {"bogie_front", "bogie", "front", 0, "", 15, false, false, nullptr},
    {"bogie_rear", "bogie", "rear", 0, "", 16, false, false, nullptr},
    {"chassis", "chassis", "", 0, "", 0, false, false, nullptr},
};

const std::vector<PivotEntry> kBike = {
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

const std::vector<PivotEntry> kBmx = {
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

const std::vector<PivotEntry> kTrailer = Join({kChassisWheelsDoors, kBodyPanels, {
    {"exhaust_ok", "exhaust", "", 0, "", 19, true, false, nullptr},
    {"misc_a", "misc", "", 1, "", 20, true, false, nullptr},
    {"misc_b", "misc", "", 2, "", 21, true, false, nullptr},
    {"misc_c", "misc", "", 3, "", 22, true, false, nullptr},
}});

const std::vector<PivotEntry> kRcHeli = {
    {"chassis_dummy", "chassis", "", 0, "", 1, true, false, nullptr},
    {"toprotor", "mainRotor", "", 0, "", 2, false, false, nullptr},
    {"backrotor", "tailRotor", "", 0, "", 3, false, false, nullptr},
    {"tail", "tail", "", 0, "", 4, false, false, nullptr},
    {"topknot", "topknot", "", 0, "", 5, false, false, nullptr},
    {"skid_left", "skid", "left", 0, "", 6, false, false, nullptr},
    {"skid_right", "skid", "right", 0, "", 7, false, false, nullptr},
};

const std::vector<PivotEntry> kRcPlane = {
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
    {"headlights", "headlights"},       {"taillights", "taillights"},
    {"headlights2", "headlights2"},     {"taillights2", "taillights2"},
    {"ped_frontseat", "pedFrontSeat"},   {"ped_backseat", "pedBackSeat"},
    {"exhaust", "exhaust"},             {"engine", "engine"},
    {"petrolcap", "petrolCap"},         {"aileron_pos", "aileronPos"},
    {"elevator_pos", "elevatorPos"},    {"rudder_pos", "rudderPos"},
    {"wingtip_pos", "wingtipPos"},      {"miscpos_a", "miscPosA"},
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

const std::vector<DummyEntry> kBoatDummies = {
    {"ped_frontseat", "pedFrontSeat"},
};

const std::vector<DummyEntry> kRcPlaneDummies = {
    {"light_tailplane", "lightTailplane"},
    {"light_left", "lightLeft"},
    {"light_right", "lightRight"},
};

const std::vector<DummyEntry> kNoDummies = {};

const std::vector<UpgradeMountEntry> kAutomobileUpgradeMounts = {
    {"ug_bonnet", "bonnet", false},           {"ug_bonnet_left", "bonnetLeft", false},
    {"ug_bonnet_right", "bonnetRight", false}, {"ug_bonnet_dam", "bonnet", true},
    {"ug_bonnet_left_dam", "bonnetLeft", true}, {"ug_bonnet_right_dam", "bonnetRight", true},
    {"ug_spoiler", "spoiler", false},         {"ug_spoiler_dam", "spoiler", true},
    {"ug_wing_left", "wingLeft", false},      {"ug_wing_right", "wingRight", false},
    {"ug_frontbullbar", "frontBullbar", false}, {"ug_backbullbar", "backBullbar", false},
    {"ug_lights", "lights", false},           {"ug_lights_dam", "lights", true},
    {"ug_roof", "roof", false},               {"ug_nitro", "nitro", false},
};

const std::vector<UpgradeMountEntry> kNoUpgradeMounts = {};

}

const std::vector<PivotEntry>& PivotTable(VehicleClass vehicleClass) {
    switch (vehicleClass) {
    case VehicleClass::Automobile:
        return kAutomobile;
    case VehicleClass::MonsterTruck:
        return kMonsterTruck;
    case VehicleClass::Quad:
        return kQuad;
    case VehicleClass::Heli:
        return kHeli;
    case VehicleClass::Plane:
        return kPlane;
    case VehicleClass::Boat:
        return kBoat;
    case VehicleClass::Train:
        return kTrain;
    case VehicleClass::RcHeli:
        return kRcHeli;
    case VehicleClass::RcPlane:
        return kRcPlane;
    case VehicleClass::Bike:
        return kBike;
    case VehicleClass::Bmx:
        return kBmx;
    case VehicleClass::Trailer:
        return kTrailer;
    }
    return kAutomobile;
}

const std::vector<DummyEntry>& DummyTable(VehicleClass vehicleClass) {
    switch (vehicleClass) {
    case VehicleClass::Plane:
        return kPlaneDummies;
    case VehicleClass::Bike:
    case VehicleClass::Bmx:
        return kBikeDummies;
    case VehicleClass::Train:
        return kTrainDummies;
    case VehicleClass::Boat:
        return kBoatDummies;
    case VehicleClass::RcPlane:
        return kRcPlaneDummies;
    case VehicleClass::RcHeli:
        return kNoDummies;
    default:
        return kCommonDummies;
    }
}

const std::vector<UpgradeMountEntry>& UpgradeMountTable(VehicleClass vehicleClass) {
    return vehicleClass == VehicleClass::Automobile ? kAutomobileUpgradeMounts : kNoUpgradeMounts;
}

bool HasExtras(VehicleClass vehicleClass) {
    return vehicleClass != VehicleClass::Boat && vehicleClass != VehicleClass::Train &&
           vehicleClass != VehicleClass::RcHeli && vehicleClass != VehicleClass::RcPlane;
}

}
