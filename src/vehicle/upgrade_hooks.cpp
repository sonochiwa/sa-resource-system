#include "vehicle/upgrade_hooks.h"

#include "core/log.h"
#include "core/module.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "game/upgrade_addresses.h"
#include "registry/content_scan.h"
#include "registry/upgrade_tables.h"
#include "vehicle/upgrade_shop.h"

#include <algorithm>
#include <cstdint>

namespace vehicle {
namespace {

constexpr wchar_t kCarmodsSwitch[] = L"RESOURCESYSTEM_CARMODS_DAT";
constexpr int16_t kNoUpgrade = -1;

using GameFunction = void(__cdecl*)();
using RestoreCarFunction = void*(__fastcall*)(void*, void*);

GameFunction g_loadVehicleUpgrades = nullptr;
RestoreCarFunction g_restoreCar = nullptr;

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

bool IsAtomicModel(void* modelInfo) {
    return modelInfo && game::ModelType(modelInfo) == game::kModelInfoTypeAtomic;
}

// CAtomicModelInfo::SetupVehicleUpgradeFlags with the slot of the asset
// instead of a name prefix.
size_t WritePartFlags(const registry::UpgradeTables& tables) {
    size_t written = 0;
    for (const registry::UpgradePartFlags& part : tables.parts) {
        void* modelInfo = game::ModelInfo(part.id);
        if (!IsAtomicModel(modelInfo)) {
            core::Log("upgrades: part %d has no atomic model info; skipped", part.id);
            continue;
        }
        uint16_t& flags = Field<uint16_t>(modelInfo, game::kModelInfoFlags);
        flags &= static_cast<uint16_t>(~(game::kFlagUsesVehicleDummy | game::kFlagCarModMask));
        flags |= static_cast<uint16_t>(part.carMod << game::kFlagCarModShift) &
                 game::kFlagCarModMask;
        flags |= game::kFlagCommonVehicleTxd;
        if (part.replacesPart) {
            flags |= game::kFlagUsesVehicleDummy;
        }
        ++written;
    }
    return written;
}

size_t WriteVehicleLists(const registry::UpgradeTables& tables) {
    size_t written = 0;
    for (const registry::VehicleUpgradeList& vehicle : tables.vehicles) {
        void* modelInfo = game::ModelInfo(vehicle.vehicleId);
        if (!modelInfo || !game::IsVehicleModel(modelInfo)) {
            continue;
        }
        auto* list = &Field<int16_t>(modelInfo, game::kVehicleUpgradeList);
        std::fill(list, list + game::kVehicleUpgradeListSize, kNoUpgrade);
        const size_t count = std::min(vehicle.parts.size(), game::kVehicleUpgradeListSize);
        for (size_t i = 0; i < count; ++i) {
            list[i] = static_cast<int16_t>(vehicle.parts[i]);
        }
        ++written;
    }
    return written;
}

void WriteWheelSets(const registry::UpgradeTables& tables) {
    for (size_t set = 0; set < registry::kWheelSetCount; ++set) {
        const std::vector<int32_t>& wheels = tables.wheelSets[set];
        const size_t count = std::min(wheels.size(), registry::kMaxWheelSetSize);
        auto* row = &At<int16_t>(game::kUpgradeWheels) + set * game::kWheelSetSize;
        for (size_t i = 0; i < count; ++i) {
            row[i] = static_cast<int16_t>(wheels[i]);
        }
        (&At<int16_t>(game::kWheelUpgradeCounts))[set] = static_cast<int16_t>(count);
    }
}

void WriteLinks(const registry::UpgradeTables& tables) {
    const size_t count = std::min(tables.links.size(), registry::kMaxUpgradeLinks);
    auto* first = &At<int16_t>(game::kLinkedUpgrades);
    auto* second = &At<int16_t>(game::kLinkedUpgrades + game::kLinkedUpgradeSecond);
    for (size_t i = 0; i < count; ++i) {
        first[i] = static_cast<int16_t>(tables.links[i].first);
        second[i] = static_cast<int16_t>(tables.links[i].second);
    }
    At<uint32_t>(game::kLinkedUpgrades + game::kLinkedUpgradeCount) =
        static_cast<uint32_t>(count);
}

void __cdecl LoadVehicleUpgradesHook() {
    const registry::Content* content = registry::ActiveContent();
    if (!content || !registry::IsServed(registry::AssetType::kUpgrade)) {
        g_loadVehicleUpgrades();
        return;
    }
    const registry::UpgradeTables& tables = content->assets.Upgrades();
    const size_t parts = WritePartFlags(tables);
    const size_t vehicles = WriteVehicleLists(tables);
    WriteWheelSets(tables);
    WriteLinks(tables);
    core::Log("upgrades: %u parts, %u vehicles with parts, wheel sets of %u, %u, %u and %u "
              "wheels and %u linked pairs from the upgrade assets",
              static_cast<unsigned>(parts), static_cast<unsigned>(vehicles),
              static_cast<unsigned>(tables.wheelSets[0].size()),
              static_cast<unsigned>(tables.wheelSets[1].size()),
              static_cast<unsigned>(tables.wheelSets[2].size()),
              static_cast<unsigned>(tables.wheelSets[3].size()),
              static_cast<unsigned>(tables.links.size()));
}

// RestoreCar requests every stored part and waits until all are loaded; a
// part whose model is gone would keep the car in the garage for good.
void* __fastcall RestoreCarHook(void* storedCar, void* edx) {
    auto* mods = &Field<int16_t>(storedCar, game::kStoredCarMods);
    for (size_t i = 0; i < game::kStoredCarModCount; ++i) {
        if (mods[i] == kNoUpgrade) {
            continue;
        }
        void* modelInfo = game::ModelInfo(mods[i]);
        const bool part = IsAtomicModel(modelInfo) &&
                          (Field<uint16_t>(modelInfo, game::kModelInfoFlags) &
                           game::kFlagCommonVehicleTxd) != 0;
        if (!part) {
            core::Log("upgrades: a stored car lists part %d, which does not exist; restored "
                      "without it",
                      mods[i]);
            mods[i] = kNoUpgrade;
        }
    }
    return g_restoreCar(storedCar, edx);
}

}  // namespace

bool CreateUpgradeHooks() {
    const bool carmods = core::kDebugBuild && core::EnvironmentFlag(kCarmodsSwitch);
    if (carmods) {
        core::Log("upgrades: %ls is set; the game reads carmods.dat and shopping.dat",
                  kCarmodsSwitch);
        return false;
    }
    if (!core::CreatePatternHook(game::kLoadVehicleUpgrades,
                                 reinterpret_cast<void*>(&LoadVehicleUpgradesHook),
                                 reinterpret_cast<void**>(&g_loadVehicleUpgrades))) {
        core::Log("upgrades: hooks not installed");
        return false;
    }
    if (!core::CreatePatternHook(game::kRestoreCar, reinterpret_cast<void*>(&RestoreCarHook),
                                 reinterpret_cast<void**>(&g_restoreCar)) ||
        !CreateShopHooks()) {
        core::RemovePatternHook(game::kRestoreCar);
        core::RemovePatternHook(game::kLoadVehicleUpgrades);
        core::Log("upgrades: hooks not installed");
        return false;
    }
    return true;
}

}  // namespace vehicle
