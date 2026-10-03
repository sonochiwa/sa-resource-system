#include "autotest/upgrade_test.h"

#include "autotest/clump_dump.h"
#include "autotest/dump_text.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "game/test_addresses.h"
#include "game/upgrade_addresses.h"
#include "game/upgrade_test_addresses.h"
#include "game/vehicle_test_addresses.h"
#include "registry/content_scan.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>

namespace autotest {
namespace {

constexpr int32_t kModelIdCount = 20000;
constexpr int16_t kNoUpgrade = -1;
// The CRT's own initial seed; any fixed value gives both passes the same
// spawn rolls.
constexpr uint32_t kSpawnSeed = 1;
constexpr const char* kShops[] = {"carmod1", "carmod2", "carmod3"};

struct Tuning {
    const char* vehicle;
    std::vector<const char*> parts;
};

// Vehicles of each garage with parts of every slot kind: mounted and
// replacement parts, linked pairs, wheels of each set, nitro, hydraulics
// and stereo.
const Tuning kTunings[] = {
    {"elegy",
     {"spl_a_l_b", "exh_a_l", "fbmp_a_l", "rbmp_a_l", "rf_a_l", "wg_l_a_l", "wheel_sr1",
      "nto_b_l", "hydralics", "stereo"}},
    {"savanna", {"exh_lr_sv1", "fbmp_lr_sv1", "rbmp_lr_sv1", "rf_lr_sv1", "wg_l_lr_sv",
                 "wheel_lr1"}},
    {"blistac", {"bntl_b_ov", "spl_b_bab_m", "exh_b_t", "rf_b_sc_r", "wg_l_b_ssk", "wheel_gn1"}},
    {"slamvan", {"fbb_lr_slv1", "bbb_lr_slv1", "exh_lr_slv1", "fbmp_lr_slv1", "wheel_lr2"}},
    {"remingtn", {"misc_c_lr_rem1", "exh_lr_rem1"}},
    {"admiral", {"nto_b_tw", "wheel_or1", "hydralics"}},
};

using SeedFunction = void(__cdecl*)(uint32_t);
using VehicleCheatFunction = uint8_t*(__cdecl*)(int32_t);
using PlayerPedFunction = uint8_t*(__cdecl*)(int32_t);
using RequestUpgradeFunction = void(__cdecl*)(int32_t, int32_t);
using AddUpgradeFunction = int32_t(__thiscall*)(void*, int32_t);
using NameFunction = void(__cdecl*)(const char*);
using PriceFunction = int32_t(__cdecl*)(uint32_t);
using TextFunction = const char*(__thiscall*)(void*, const char*);

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

template <typename T>
T& Field(const void* object, size_t offset) {
    return *reinterpret_cast<T*>(const_cast<uint8_t*>(static_cast<const uint8_t*>(object)) +
                                 offset);
}

const char* Name(int32_t id) {
    const registry::Content* content = registry::ActiveContent();
    const registry::Asset* asset = content ? content->assets.FindById(id) : nullptr;
    return asset ? asset->modelName.c_str() : "?";
}

std::string IdList(const int16_t* ids, size_t count) {
    std::string text;
    for (size_t i = 0; i < count; ++i) {
        text += (i == 0 ? "" : " ") + std::to_string(ids[i]);
    }
    return text;
}

uint8_t* Player() {
    return reinterpret_cast<PlayerPedFunction>(game::kFindPlayerPed.address)(-1);
}

void LogParts() {
    for (int32_t id = 0; id < kModelIdCount; ++id) {
        void* modelInfo = game::ModelInfo(id);
        if (!modelInfo || game::ModelType(modelInfo) != game::kModelInfoTypeAtomic) {
            continue;
        }
        const uint16_t flags = Field<uint16_t>(modelInfo, game::kModelInfoFlags);
        if ((flags & game::kFlagCommonVehicleTxd) != 0) {
            core::Log("upgrade test: part %d %s slot %u replaces %d", id, Name(id),
                      (flags & game::kFlagCarModMask) >> game::kFlagCarModShift,
                      (flags & game::kFlagUsesVehicleDummy) != 0 ? 1 : 0);
        }
    }
}

void LogVehicleLists() {
    for (int32_t id = 0; id < kModelIdCount; ++id) {
        void* modelInfo = game::ModelInfo(id);
        if (!modelInfo || !game::IsVehicleModel(modelInfo)) {
            continue;
        }
        const auto* list = &Field<int16_t>(modelInfo, game::kVehicleUpgradeList);
        if (list[0] != kNoUpgrade) {
            core::Log("upgrade test: vehicle %d %s takes %s", id, Name(id),
                      IdList(list, game::kVehicleUpgradeListSize).c_str());
        }
    }
}

void LogWheelSetsAndLinks() {
    for (size_t set = 0; set < game::kWheelSetCount; ++set) {
        const int16_t count = (&At<int16_t>(game::kWheelUpgradeCounts))[set];
        const int16_t* row = &At<int16_t>(game::kUpgradeWheels) + set * game::kWheelSetSize;
        core::Log("upgrade test: wheel set %u: %s", static_cast<unsigned>(set),
                  IdList(row, static_cast<size_t>(count)).c_str());
    }
    const auto count = At<uint32_t>(game::kLinkedUpgrades + game::kLinkedUpgradeCount);
    const auto* first = &At<int16_t>(game::kLinkedUpgrades);
    const auto* second = &At<int16_t>(game::kLinkedUpgrades + game::kLinkedUpgradeSecond);
    std::vector<std::pair<int16_t, int16_t>> pairs;
    for (uint32_t i = 0; i < count; ++i) {
        pairs.emplace_back(std::min(first[i], second[i]), std::max(first[i], second[i]));
    }
    std::sort(pairs.begin(), pairs.end());
    for (const auto& [a, b] : pairs) {
        core::Log("upgrade test: link %d %s - %d %s", a, Name(a), b, Name(b));
    }
}

void TuneVehicle(const Tuning& tuning) {
    const int32_t id = ModelIdOf(tuning.vehicle);
    // A spawned car's hydraulics (lowriders) and extras are random rolls;
    // without a fixed seed the two passes compare different cars.
    reinterpret_cast<SeedFunction>(game::kSeedRandom.address)(kSpawnSeed);
    uint8_t* vehicle =
        id >= 0 ? reinterpret_cast<VehicleCheatFunction>(game::kVehicleCheat.address)(id)
                : nullptr;
    if (!vehicle) {
        core::Log("upgrade test: %s cannot be spawned", tuning.vehicle);
        return;
    }
    Field<uint32_t>(vehicle, game::kVehicleCreatedBy) = game::kMissionVehicle;
    for (const char* part : tuning.parts) {
        FitUpgrade(vehicle, ModelIdOf(part));
    }
    const std::vector<int32_t> fitted = FittedUpgrades(vehicle);
    std::string text;
    for (const int32_t part : fitted) {
        text += " " + std::to_string(part) + " " + Name(part);
    }
    core::Log("upgrade test: %s fitted%s", tuning.vehicle, text.c_str());
    const auto* clump = Field<const game::RpClump*>(vehicle, game::kEntityRwObject);
    Lines lines;
    Indent(lines, FrameBlock(static_cast<game::RwFrame*>(clump->object.parent)),
           "upgrade test:   ");
    Emit(lines);
    AsPlayerVehicle(vehicle, [&tuning] {
        for (const char* shop : kShops) {
            const std::vector<int32_t> items = ShopItems(shop);
            core::Log("upgrade test: %s %s: %u items", tuning.vehicle, shop,
                      static_cast<unsigned>(items.size()));
            for (const int32_t item : items) {
                core::Log("upgrade test:   %s", ShopItemText(item).c_str());
            }
        }
    });
}

}  // namespace

bool PrepareUpgradeCalls() {
    for (const core::PatternSite* site :
         {&game::kSeedRandom, &game::kVehicleCheat, &game::kFindPlayerPed,
          &game::kRequestVehicleUpgrade, &game::kAddVehicleUpgrade, &game::kShopLoadShop,
          &game::kShopGetPrice, &game::kShopBuy, &game::kTextGet}) {
        if (!core::VerifyPattern(*site)) {
            core::Log("upgrade test: unexpected code, not started");
            return false;
        }
    }
    return true;
}

int32_t ModelIdOf(const char* modelName) {
    const registry::Content* content = registry::ActiveContent();
    const registry::Asset* asset = content ? content->assets.FindByModelName(modelName) : nullptr;
    return asset ? asset->Id() : -1;
}

void LoadUpgrade(int32_t part) {
    reinterpret_cast<RequestUpgradeFunction>(game::kRequestVehicleUpgrade.address)(
        part, game::kStreamingGameRequired);
    game::LoadAllRequestedModels(false);
}

void FitUpgrade(uint8_t* vehicle, int32_t part) {
    if (part < 0) {
        return;
    }
    LoadUpgrade(part);
    reinterpret_cast<AddUpgradeFunction>(game::kAddVehicleUpgrade.address)(vehicle, part);
}

void AsPlayerVehicle(uint8_t* vehicle, const std::function<void()>& run) {
    uint8_t* player = Player();
    uint32_t& flags = Field<uint32_t>(player, game::kPedFlags);
    void*& current = Field<void*>(player, game::kPedVehicle);
    const uint32_t savedFlags = flags;
    void* const savedVehicle = current;
    flags |= game::kPedInVehicle;
    current = vehicle;
    run();
    flags = savedFlags;
    current = savedVehicle;
}

std::vector<int32_t> ShopItems(const char* shop) {
    At<char>(game::kShopLoaded) = '\0';
    reinterpret_cast<NameFunction>(game::kShopLoadShop.address)(shop);
    const auto count = At<int32_t>(game::kShopItemCount);
    const auto* contents = &At<uint32_t>(game::kShopContents);
    return std::vector<int32_t>(contents, contents + count);
}

std::string ShopItemText(int32_t id) {
    const auto count = At<int32_t>(game::kShopPriceCount);
    std::string tag = "?";
    for (int32_t i = 0; i < count; ++i) {
        const uintptr_t entry = game::kShopPrices + i * game::kShopPriceSize;
        if (At<uint32_t>(entry) == static_cast<uint32_t>(id)) {
            const char* name = &At<char>(entry + game::kShopPriceNameTag);
            tag.assign(name, strnlen(name, game::kShopNameTagSize));
            break;
        }
    }
    const int32_t price =
        reinterpret_cast<PriceFunction>(game::kShopGetPrice.address)(static_cast<uint32_t>(id));
    const char* text = reinterpret_cast<TextFunction>(game::kTextGet.address)(
        reinterpret_cast<void*>(game::kTheText), tag.c_str());
    return Format("%d %s %d %s '%s'", id, Name(id), price, tag.c_str(), text ? text : "");
}

std::vector<int32_t> FittedUpgrades(const uint8_t* vehicle) {
    std::vector<int32_t> parts;
    const auto* upgrades = &Field<int16_t>(vehicle, game::kVehicleUpgrades);
    for (size_t i = 0; i < game::kVehicleUpgradeCount; ++i) {
        if (upgrades[i] != kNoUpgrade) {
            parts.push_back(upgrades[i]);
        }
    }
    return parts;
}

bool RunUpgradeTest() {
    if (!PrepareUpgradeCalls()) {
        return false;
    }
    LogParts();
    LogVehicleLists();
    LogWheelSetsAndLinks();
    for (const Tuning& tuning : kTunings) {
        TuneVehicle(tuning);
    }
    return true;
}

}  // namespace autotest
