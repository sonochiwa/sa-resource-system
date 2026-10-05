#pragma once

#include "registry/asset.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

// The engine's vehicle upgrade tables, built from the upgrade assets and
// the vehicles' upgrades lists instead of carmods.dat (format.md 7.4): the
// slot of each part, the parts each vehicle takes, the wheel sets and the
// linked pairs, and the parts the mod garages sell.
namespace registry {

// The carmods.dat limits: a vehicle's list holds 18 parts, the last two
// hydraulics and stereo (the mod garage script reads the first 16); a wheel
// set 15 wheels; the linked list 30 pairs.
constexpr size_t kMaxVehicleUpgrades = 16;
constexpr size_t kWheelSetCount = 4;
constexpr size_t kMaxWheelSetSize = 15;
constexpr size_t kMaxUpgradeLinks = 30;

// Mod garages: the shopping.dat shops carmod1, carmod2 and carmod3.
enum class Garage : uint8_t { kTransfender, kLocoLowCo, kWheelArchAngels, kCount };
const char* GarageName(Garage garage);
const char* GarageShop(Garage garage);

// A slot of gtasa-extras.schema.json upgradeSlot: the engine's CarMod (an upgrade
// mount, or the component ID a replacement part stands for) and whether the
// part replaces a vehicle part. False for an unknown name.
bool UpgradeSlotMod(std::string_view slot, uint8_t& carMod, bool& replacesPart);

struct UpgradePartFlags {
    int32_t id = -1;
    uint8_t carMod = 0;
    bool replacesPart = false;
};

struct VehicleUpgradeList {
    int32_t vehicleId = -1;
    // The vehicle's parts, then hydraulics and stereo.
    std::vector<int32_t> parts;
};

struct UpgradeShopItem {
    int32_t id = -1;
    int32_t price = 0;
    // A GXT key, or empty to show name.
    std::string nameTag;
    std::string name;
    // Bit per Garage.
    uint8_t garages = 0;
};

struct UpgradeTables {
    std::vector<UpgradePartFlags> parts;
    std::vector<VehicleUpgradeList> vehicles;
    std::array<std::vector<int32_t>, kWheelSetCount> wheelSets;
    std::vector<std::pair<int32_t, int32_t>> links;
    std::vector<UpgradeShopItem> shop;
};

using AssetFinder = std::function<const Asset*(std::string_view path)>;

// Builds the tables from the assets with IDs, in asset order. Notes, in the
// registry's "<level>: <path> (<layer>): <message>" form, report references
// to assets that are no part or no vehicle and entries beyond the limits,
// which are left out.
void BuildUpgradeTables(const std::vector<Asset>& assets, const AssetFinder& find,
                        UpgradeTables& tables, std::vector<std::string>& notes);

}  // namespace registry
