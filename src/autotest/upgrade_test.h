#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Debug autotest of the vehicle upgrade tables, selected by
// RESOURCESYSTEM_AUTOTEST=upgrades: logs the slot of every upgrade part, the
// parts each vehicle takes, the wheel sets and the linked pairs, then fits
// vanilla parts to a few vehicles and logs each vehicle's fitted parts, its
// frame tree with the part atomics and the items, prices and names of the
// three mod garages for it. Run once with RESOURCESYSTEM_CARMODS_DAT=1 (the
// game reads carmods.dat and shopping.dat) and once without (the tables come
// from the assets); the two logs compare line by line. Every line starts
// with "upgrade test:".
namespace autotest {

constexpr wchar_t kUpgradeTest[] = L"upgrades";

// Runs in the first game frame. False when a game site does not match.
bool RunUpgradeTest();

// Shared with the content test (autotest/new_upgrade_test.h). Each needs
// PrepareUpgradeCalls() to have succeeded.
bool PrepareUpgradeCalls();
// The model ID of an asset by model name, -1 without one.
int32_t ModelIdOf(const char* modelName);
// Requests a part and its partner and loads them.
void LoadUpgrade(int32_t part);
// Loads a part and its partner and fits them.
void FitUpgrade(uint8_t* vehicle, int32_t part);
// Runs run with FindPlayerVehicle answering the vehicle, as if the player sat
// in it; the garage functions ask no more of the player, who is not moved.
void AsPlayerVehicle(uint8_t* vehicle, const std::function<void()>& run);
// Loads the items of a mod garage shop for the player's vehicle, as the
// garage script does, and returns them.
std::vector<int32_t> ShopItems(const char* shop);
// "<id> <model> <price> <name tag> '<text>'" of a loaded car mod item.
std::string ShopItemText(int32_t id);
// The fitted parts of a vehicle.
std::vector<int32_t> FittedUpgrades(const uint8_t* vehicle);

}  // namespace autotest
