#pragma once

#include "converter/convert/game_files.h"

#include <cstdint>
#include <string>
#include <vector>

namespace convert {

// A vehicle's lines from data\vehicles.ide (cars), carcols.dat (car, car4)
// and carmods.dat (mods), read as CFileLoader and CVehicleModelInfo read them.
struct VehicleDefinition {
    int id = 0;
    std::string model;
    std::string txd;
    std::string ideType;
    std::string handlingId;
    std::string gameName;
    std::string anims;
    std::string vehicleClass;
    int frequency = 0;
    uint32_t flags = 0;
    uint32_t compRules = 0;
    // Columns 12-14: wheel model ID (bike steer angle for bikes), wheel scales.
    bool hasWheelColumns = false;
    int wheelModel = -1;
    // Logical path resolved through the final model catalog for non-bikes.
    std::string wheelAsset;
    double wheelScaleFront = 0.7;
    double wheelScaleRear = 0.7;
    bool hasUpgradeClass = false;
    int upgradeClass = -1;
    std::vector<std::vector<int>> colors;
    // The upgrade list the mods lines leave the vehicle, hydralics and stereo
    // included (VehicleUpgradeLists); empty when no mods line names it.
    std::vector<std::string> upgrades;
};

bool LoadVehicleDefinition(const GameFiles& files, const std::string& model,
                           VehicleDefinition& definition, std::string& error);

// Model names of every cars line, in file order.
bool ListVehicleModels(const GameFiles& files, std::vector<std::string>& models,
                       std::string& error);

}
