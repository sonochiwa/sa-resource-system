#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

// What the game's data files say about the vehicle upgrade parts of
// veh_mods.ide: the slot SetupVehicleUpgradeFlags derives from the name, the
// link and wheel lines of carmods.dat, and the car mod price and mod garage
// shops of shopping.dat (format.md 7.4).
namespace convert {

struct UpgradeInfo {
    // An gtasa-extras.schema.json upgradeSlot; empty when the name has no known prefix.
    std::string slot;
    // The model the carmods.dat link section pairs the part with, lower case.
    std::string linked;
    // Wheel set and position in it, counted over every wheel line of the set.
    std::vector<std::pair<int, int>> wheelSets;
    bool priced = false;
    int price = 0;
    std::string nameTag;
    // gtasa-extras.schema.json upgradeGarage names of the shops that list it.
    std::vector<std::string> garages;
};

// The upgradeSlot CAtomicModelInfo::SetupVehicleUpgradeFlags gives a model
// name (lower case), or empty.
std::string UpgradeSlotOf(const std::string& lowerName);

class UpgradeCatalog {
public:
    // Reads data\carmods.dat and data\shopping.dat.
    bool Load(const std::filesystem::path& gameDir, std::string& error);

    // The data of a part by lower-case model name.
    UpgradeInfo Info(const std::string& lowerName) const;

private:
    std::map<std::string, std::string> links_;
    std::map<std::string, std::vector<std::pair<int, int>>> wheelSets_;
    std::map<std::string, std::pair<int, std::string>> prices_;
    std::map<std::string, std::vector<std::string>> garages_;
};

}
