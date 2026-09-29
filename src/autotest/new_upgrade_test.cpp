#include "autotest/new_upgrade_test.h"

#include "autotest/upgrade_test.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/test_addresses.h"
#include "game/upgrade_addresses.h"
#include "game/upgrade_test_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace autotest {
namespace {

// The test mod's parts (autotest\run-content.ps1).
constexpr const char* kVehicle = "elegy";
constexpr const char* kSpoiler = "test_spoiler";
constexpr const char* kWheels = "test_wheel";
constexpr const char* kWheelArchAngels = "carmod3";
constexpr const char* kTransfender = "carmod1";
// The car goes into the last slot of the last safe house, which the new
// game's garages do not touch.
constexpr size_t kSafeHouse = game::kSafeHouseCount - 1;
constexpr size_t kSlot = game::kCarsPerSafeHouse - 1;
constexpr uint32_t kRestoreMilliseconds = 10000;

using VehicleCheatFunction = uint8_t*(__cdecl*)(int32_t);
using BuyFunction = void(__cdecl*)(uint32_t, int32_t);
using StoreCarFunction = void(__thiscall*)(void*, void*);
using RestoreCarFunction = uint8_t*(__thiscall*)(void*);

enum class Step { kStart, kRestore, kDone };

Step g_step = Step::kStart;
uint32_t g_since = 0;

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

uint32_t Now() {
    return *reinterpret_cast<const uint32_t*>(game::kGameTime);
}

uint8_t* StoredCar() {
    return reinterpret_cast<uint8_t*>(game::kCarsInSafeHouse +
                                      (kSafeHouse * game::kCarsPerSafeHouse + kSlot) *
                                          game::kStoredCarSize);
}

std::vector<int32_t> StoredParts() {
    std::vector<int32_t> parts;
    const auto* mods = &Field<int16_t>(StoredCar(), game::kStoredCarMods);
    for (size_t i = 0; i < game::kStoredCarModCount; ++i) {
        if (mods[i] >= 0) {
            parts.push_back(mods[i]);
        }
    }
    return parts;
}

bool Contains(const std::vector<int32_t>& ids, int32_t id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

const char* Verdict(bool ok) {
    return ok ? "yes" : "NO";
}

void CheckShops(int32_t spoiler, int32_t wheels) {
    const std::vector<int32_t> angels = ShopItems(kWheelArchAngels);
    core::Log("new upgrade test: Wheel Arch Angels lists the spoiler: %s, the wheels: %s",
              Verdict(Contains(angels, spoiler)), Verdict(Contains(angels, wheels)));
    const std::vector<int32_t> transfender = ShopItems(kTransfender);
    core::Log("new upgrade test: TransFender lists the wheels: %s, not the spoiler: %s",
              Verdict(Contains(transfender, wheels)),
              Verdict(!Contains(transfender, spoiler)));
    ShopItems(kWheelArchAngels);
    for (const int32_t part : {spoiler, wheels}) {
        core::Log("new upgrade test: item %s", ShopItemText(part).c_str());
    }
}

// Save pass: the shops, the purchase and the garage slot, in one frame.
void RunSave() {
    const int32_t elegy = ModelIdOf(kVehicle);
    const int32_t spoiler = ModelIdOf(kSpoiler);
    const int32_t wheels = ModelIdOf(kWheels);
    uint8_t* vehicle =
        elegy >= 0 ? reinterpret_cast<VehicleCheatFunction>(game::kVehicleCheat.address)(elegy)
                   : nullptr;
    if (!vehicle || spoiler < 0 || wheels < 0) {
        core::Log("new upgrade test: FAILED: elegy %d, spoiler %d, wheels %d", elegy, spoiler,
                  wheels);
        return;
    }
    Field<uint32_t>(vehicle, game::kVehicleCreatedBy) = game::kMissionVehicle;
    AsPlayerVehicle(vehicle, [spoiler, wheels] {
        CheckShops(spoiler, wheels);
        for (const int32_t part : {spoiler, wheels}) {
            LoadUpgrade(part);
            reinterpret_cast<BuyFunction>(game::kShopBuy.address)(static_cast<uint32_t>(part),
                                                                  0);
        }
    });
    const std::vector<int32_t> fitted = FittedUpgrades(vehicle);
    core::Log("new upgrade test: bought and fitted: spoiler %s, wheels %s",
              Verdict(Contains(fitted, spoiler)), Verdict(Contains(fitted, wheels)));
    reinterpret_cast<StoreCarFunction>(game::kStoreCar.address)(StoredCar(), vehicle);
    const std::vector<int32_t> stored = StoredParts();
    core::Log("new upgrade test: stored in safe house %u slot %u: model %u with the spoiler: "
              "%s, the wheels: %s",
              static_cast<unsigned>(kSafeHouse), static_cast<unsigned>(kSlot),
              Field<uint16_t>(StoredCar(), game::kStoredCarModel),
              Verdict(Contains(stored, spoiler)), Verdict(Contains(stored, wheels)));
}

}  // namespace

bool PrepareNewUpgradeTest() {
    for (const core::PatternSite* site : {&game::kStoreCar, &game::kRestoreCar}) {
        if (!core::VerifyPattern(*site)) {
            core::Log("new upgrade test: unexpected code, not started");
            return false;
        }
    }
    return PrepareUpgradeCalls();
}

bool RunNewUpgradeTest(bool save) {
    const int32_t spoiler = ModelIdOf(kSpoiler);
    const int32_t wheels = ModelIdOf(kWheels);
    switch (g_step) {
    case Step::kStart:
        if (save) {
            RunSave();
            g_step = Step::kDone;
            return true;
        }
        core::Log("new upgrade test: stored car model %u lists the spoiler: %s, the wheels: %s",
                  Field<uint16_t>(StoredCar(), game::kStoredCarModel),
                  Verdict(Contains(StoredParts(), spoiler)),
                  Verdict(Contains(StoredParts(), wheels)));
        g_since = Now();
        g_step = Step::kRestore;
        return false;
    case Step::kRestore:
        if (uint8_t* vehicle =
                reinterpret_cast<RestoreCarFunction>(game::kRestoreCar.address)(StoredCar())) {
            const std::vector<int32_t> fitted = FittedUpgrades(vehicle);
            core::Log("new upgrade test: restored from the garage with the spoiler: %s, the "
                      "wheels: %s",
                      Verdict(Contains(fitted, spoiler)), Verdict(Contains(fitted, wheels)));
            g_step = Step::kDone;
        } else if (Now() - g_since > kRestoreMilliseconds) {
            core::Log("new upgrade test: the stored car was NOT RESTORED");
            g_step = Step::kDone;
        }
        return g_step == Step::kDone;
    case Step::kDone:
        return true;
    }
    return true;
}

}  // namespace autotest
