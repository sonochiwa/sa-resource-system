#include "upgrade_tests.h"

#include "registry/asset.h"
#include "registry/upgrade_tables.h"
#include "test_support.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tests {
namespace {

registry::Asset Vehicle(const std::string& name, int32_t id,
                        const std::vector<std::string>& upgrades) {
    registry::Asset asset;
    asset.path = "vehicles/" + name;
    asset.key = asset.path;
    asset.modelName = name;
    asset.type = registry::AssetType::kVehicle;
    asset.ids = {id};
    asset.layerName = "base";
    for (const std::string& part : upgrades) {
        asset.upgrades.push_back("vehicles/upgrades/" + part);
    }
    return asset;
}

registry::Asset Part(const std::string& name, int32_t id, const std::string& slot) {
    registry::Asset asset;
    asset.path = "vehicles/upgrades/" + name;
    asset.key = asset.path;
    asset.modelName = name;
    asset.type = registry::AssetType::kUpgrade;
    asset.ids = {id};
    asset.layerName = "base";
    asset.upgrade.slot = slot;
    return asset;
}

// Vehicles and parts covering own lists, wheel sets, links, a sold part and an
// overfull vehicle.
std::vector<registry::Asset> UpgradeAssets() {
    std::vector<registry::Asset> assets = {
        Vehicle("elegy", 562, {"spl_a", "exh_a", "spl_a"}),
        Vehicle("infernus", 411, {"nto_b_s"}),
        Vehicle("plain", 400, {}),
        Vehicle("full", 401, {}),
        Part("hydralics", 1087, "hydraulics"),
        Part("stereo", 1086, "stereo"),
        Part("spl_a", 1000, "spoiler"),
        Part("exh_a", 1001, "exhaust"),
        Part("nto_b_s", 1009, "nitro"),
        Part("wg_l_a", 1003, "wingLeft"),
        Part("wg_r_a", 1004, "wingRight"),
        Part("wheel_a", 1025, "wheel"),
        Part("wheel_b", 1073, "wheel"),
        Part("new_spoiler", 11700, "spoiler"),
        Part("new_wheel", 11701, "wheel"),
    };
    for (int i = 0; i < 17; ++i) {
        const std::string name = "part" + std::to_string(i);
        assets[3].upgrades.push_back("vehicles/upgrades/" + name);
        assets.push_back(Part(name, 12000 + i, "roof"));
    }
    for (registry::Asset& asset : assets) {
        registry::UpgradePart& part = asset.upgrade;
        if (asset.modelName == "wg_l_a") {
            part.linked = "vehicles/upgrades/wg_r_a";
        } else if (asset.modelName == "wg_r_a") {
            part.linked = "vehicles/upgrades/wg_l_a";
        } else if (asset.modelName == "wheel_a") {
            part.wheelSets = {{0, 1}};
        } else if (asset.modelName == "wheel_b") {
            part.wheelSets = {{0, 0}, {1, -1}};
        } else if (asset.modelName == "new_wheel") {
            part.wheelSets = {{0, -1}};
        } else if (asset.modelName == "exh_a") {
            part.vehicles = {"vehicles/elegy"};
        } else if (asset.modelName == "new_spoiler") {
            part.vehicles = {"vehicles/elegy", "vehicles/missing"};
            part.sold = true;
            part.price = 1234;
            part.garages = {"wheelArchAngels"};
        }
    }
    return assets;
}

// The tables the loader writes where the game reads carmods.dat (format.md
// 7.4): vehicle lists with hydraulics and stereo last, wheel sets by
// position, linked pairs once, and the limits of the engine's arrays.
void TestUpgradeTables() {
    const std::vector<registry::Asset> assets = UpgradeAssets();
    const registry::AssetFinder find = [&assets](std::string_view path) {
        for (const registry::Asset& asset : assets) {
            if (asset.path == path) {
                return &asset;
            }
        }
        return static_cast<const registry::Asset*>(nullptr);
    };
    registry::UpgradeTables tables;
    std::vector<std::string> notes;
    registry::BuildUpgradeTables(assets, find, tables, notes);
    const auto list = [&tables](int32_t vehicle) {
        for (const registry::VehicleUpgradeList& entry : tables.vehicles) {
            if (entry.vehicleId == vehicle) {
                return entry.parts;
            }
        }
        return std::vector<int32_t>{-1};
    };
    Check(list(562) == std::vector<int32_t>({1000, 1001, 1000, 11700, 1087, 1086}),
          "a vehicle takes its own parts as listed, twice when named twice, then the other "
          "parts naming it, then hydraulics and stereo");
    Check(list(411) == std::vector<int32_t>({1009, 1087, 1086}),
          "hydraulics and stereo join every vehicle that takes a part");
    Check(list(400) == std::vector<int32_t>({-1}), "a vehicle without parts gets no list");
    Check(list(401).size() == 18 && HasNote(notes, "part16 is left out"),
          "a vehicle takes 16 parts besides hydraulics and stereo");
    Check(HasNote(notes, "vehicles names vehicles/missing"),
          "vehicles naming no vehicle asset is reported");
    Check(tables.wheelSets[0] == std::vector<int32_t>({1073, 1025, 11701}) &&
              tables.wheelSets[1] == std::vector<int32_t>({1073}) && tables.wheelSets[2].empty(),
          "wheel sets hold positioned wheels in order, then the others");
    Check(tables.links.size() == 1 && tables.links[0] == std::make_pair(1003, 1004),
          "a pair named on both parts is linked once");
    bool exhaust = false;
    bool spoiler = false;
    for (const registry::UpgradePartFlags& part : tables.parts) {
        exhaust = exhaust || (part.id == 1001 && part.carMod == 19 && part.replacesPart);
        spoiler = spoiler || (part.id == 11700 && part.carMod == 6 && !part.replacesPart);
    }
    Check(exhaust && spoiler, "slots map to the engine's CarMod values");
    Check(tables.shop.size() == 1 && tables.shop[0].id == 11700 && tables.shop[0].price == 1234 &&
              tables.shop[0].name == "new_spoiler" && tables.shop[0].garages == 4,
          "a sold part is a shop item named after its model by default");
}

}  // namespace

void RunUpgradeTests() {
    std::printf("upgrades\n");
    TestUpgradeTables();
}

}  // namespace tests
