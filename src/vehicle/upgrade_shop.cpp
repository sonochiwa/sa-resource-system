#include "vehicle/upgrade_shop.h"

#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/upgrade_addresses.h"
#include "registry/content_scan.h"
#include "registry/upgrade_tables.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <map>
#include <string>

namespace vehicle {
namespace {

// Name tags of parts without one: the prefix and the model ID, at most 7
// characters, as a GXT key holds.
constexpr char kTagPrefix[] = "RS";
// CShopping::IncrementStat skips stat index -1.
constexpr int8_t kNoStat = -1;

using GameFunction = void(__cdecl*)();
using NameFunction = void(__cdecl*)(const char*);
using TextFunction = const char*(__fastcall*)(void*, void*, const char*);
using ValidModFunction = bool(__cdecl*)(uint32_t, void*);
using PlayerVehicleFunction = void*(__cdecl*)(int32_t, bool);

GameFunction g_loadStats = nullptr;
NameFunction g_loadPrices = nullptr;
NameFunction g_loadShop = nullptr;
TextFunction g_textGet = nullptr;

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

struct ShopData {
    std::map<int32_t, const registry::UpgradeShopItem*> items;
    // Generated name tags and the text each stands for.
    std::map<std::string, std::string> texts;
    std::map<int32_t, std::string> tags;
};

std::string TagOf(const registry::UpgradeShopItem& item) {
    return item.nameTag.empty() ? kTagPrefix + std::to_string(item.id) : item.nameTag;
}

// The shop entries of the active content; empty before it is active.
const ShopData& Shop() {
    static ShopData data;
    static bool built = false;
    const registry::Content* content = registry::ActiveContent();
    if (built || !content || !registry::IsServed(registry::AssetType::kUpgrade)) {
        return data;
    }
    built = true;
    for (const registry::UpgradeShopItem& item : content->assets.Upgrades().shop) {
        data.items[item.id] = &item;
        data.tags[item.id] = TagOf(item);
        if (item.nameTag.empty()) {
            data.texts[TagOf(item)] = item.name;
        }
    }
    return data;
}

// A served upgrade part: the assets decide where it is sold.
bool IsPart(int32_t modelId) {
    const registry::Asset* asset = registry::ServedAsset(modelId);
    return asset && asset->type == registry::AssetType::kUpgrade;
}

void __cdecl LoadStatsHook() {
    g_loadStats();
    auto* keys = &At<uint32_t>(game::kShopKeys);
    uint32_t& count = At<uint32_t>(game::kShopKeyCount);
    size_t added = 0;
    for (const auto& [id, item] : Shop().items) {
        bool known = false;
        for (size_t i = 0; i < game::kShopKeyCapacity && !known; ++i) {
            known = keys[i] == static_cast<uint32_t>(id);
        }
        if (known) {
            continue;
        }
        if (count >= game::kShopKeyCapacity) {
            core::Log("upgrades: the shop item table is full; part %d cannot be bought", id);
            continue;
        }
        keys[count] = static_cast<uint32_t>(id);
        auto* stats =
            &At<int8_t>(game::kShopStatModifiers + count * game::kShopStatModifierSize);
        stats[0] = kNoStat;
        stats[1] = 0;
        stats[2] = kNoStat;
        stats[3] = 0;
        At<bool>(game::kShopBought + count) = false;
        ++count;
        ++added;
    }
    if (added != 0) {
        core::Log("upgrades: %u parts added to the shop items", static_cast<unsigned>(added));
    }
}

void SetPrice(uint8_t* entry, const registry::UpgradeShopItem& item, const std::string& tag) {
    *reinterpret_cast<uint32_t*>(entry + game::kShopPricePrice) =
        static_cast<uint32_t>(item.price);
    char* nameTag = reinterpret_cast<char*>(entry + game::kShopPriceNameTag);
    std::memset(nameTag, 0, game::kShopNameTagSize);
    std::memcpy(nameTag, tag.data(), std::min(tag.size(), game::kShopNameTagSize - 1));
}

void __cdecl LoadPricesHook(const char* section) {
    g_loadPrices(section);
    const ShopData& shop = Shop();
    if (shop.items.empty() ||
        At<int32_t>(game::kShopPriceSection) != game::kPriceSectionCarMods) {
        return;
    }
    int32_t& count = At<int32_t>(game::kShopPriceCount);
    std::map<int32_t, bool> listed;
    for (int32_t i = 0; i < count; ++i) {
        auto* entry = reinterpret_cast<uint8_t*>(game::kShopPrices + i * game::kShopPriceSize);
        const auto key = static_cast<int32_t>(*reinterpret_cast<uint32_t*>(entry));
        const auto found = shop.items.find(key);
        if (found != shop.items.end()) {
            SetPrice(entry, *found->second, shop.tags.at(key));
            listed[key] = true;
        }
    }
    for (const auto& [id, item] : shop.items) {
        if (listed.count(id) != 0) {
            continue;
        }
        if (count >= static_cast<int32_t>(game::kShopPriceCapacity)) {
            core::Log("upgrades: the price table is full; part %d has no price", id);
            continue;
        }
        uint8_t* entry =
            reinterpret_cast<uint8_t*>(game::kShopPrices + count * game::kShopPriceSize);
        std::memset(entry, 0, game::kShopPriceSize);
        *reinterpret_cast<uint32_t*>(entry) = static_cast<uint32_t>(id);
        SetPrice(entry, *item, shop.tags.at(id));
        ++count;
    }
}

// The garage of a mod garage shop, or kCount.
registry::Garage GarageOf(const char* shop) {
    for (size_t i = 0; i < static_cast<size_t>(registry::Garage::kCount); ++i) {
        const auto garage = static_cast<registry::Garage>(i);
        if (_stricmp(shop, registry::GarageShop(garage)) == 0) {
            return garage;
        }
    }
    return registry::Garage::kCount;
}

void __cdecl LoadShopHook(const char* name) {
    const std::string shopName = name;
    g_loadShop(name);
    const ShopData& shop = Shop();
    const registry::Garage garage = GarageOf(shopName.c_str());
    if (shop.items.empty() || garage == registry::Garage::kCount ||
        At<int32_t>(game::kShopPriceSection) != game::kPriceSectionCarMods) {
        return;
    }
    const auto bit = static_cast<uint8_t>(1u << static_cast<uint32_t>(garage));
    auto* contents = &At<uint32_t>(game::kShopContents);
    int32_t& count = At<int32_t>(game::kShopItemCount);
    int32_t kept = 0;
    std::map<int32_t, bool> present;
    for (int32_t i = 0; i < count; ++i) {
        const auto id = static_cast<int32_t>(contents[i]);
        const auto found = shop.items.find(id);
        const bool sold = found != shop.items.end() && (found->second->garages & bit) != 0;
        if (!IsPart(id) || sold) {
            contents[kept++] = contents[i];
            present[id] = true;
        }
    }
    void* vehicle =
        reinterpret_cast<PlayerVehicleFunction>(game::kFindPlayerVehicle.address)(-1, false);
    const auto valid = reinterpret_cast<ValidModFunction>(game::kIsValidModForVehicle.address);
    for (const auto& [id, item] : shop.items) {
        if ((item->garages & bit) == 0 || present.count(id) != 0 || !vehicle ||
            !valid(static_cast<uint32_t>(id), vehicle)) {
            continue;
        }
        if (kept >= static_cast<int32_t>(game::kShopContentCapacity)) {
            core::Log("upgrades: %s is full; part %d is not offered", shopName.c_str(), id);
            continue;
        }
        contents[kept++] = static_cast<uint32_t>(id);
    }
    count = kept;
}

// The texts of generated name tags; every other key goes to the game.
const char* __fastcall TextGetHook(void* text, void* edx, const char* key) {
    if (key && key[0] == kTagPrefix[0] && key[1] == kTagPrefix[1]) {
        const ShopData& shop = Shop();
        const auto found = shop.texts.find(key);
        if (found != shop.texts.end()) {
            return found->second.c_str();
        }
    }
    return g_textGet(text, edx, key);
}

struct HookEntry {
    const core::PatternSite& site;
    void* detour;
    void** original;
};

}  // namespace

bool CreateShopHooks() {
    for (const core::PatternSite* site :
         {&game::kIsValidModForVehicle, &game::kFindPlayerVehicle}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    const HookEntry hooks[] = {
        {game::kShopLoadStats, reinterpret_cast<void*>(&LoadStatsHook),
         reinterpret_cast<void**>(&g_loadStats)},
        {game::kShopLoadPrices, reinterpret_cast<void*>(&LoadPricesHook),
         reinterpret_cast<void**>(&g_loadPrices)},
        {game::kShopLoadShop, reinterpret_cast<void*>(&LoadShopHook),
         reinterpret_cast<void**>(&g_loadShop)},
        {game::kTextGet, reinterpret_cast<void*>(&TextGetHook),
         reinterpret_cast<void**>(&g_textGet)},
    };
    size_t created = 0;
    for (; created < std::size(hooks); ++created) {
        if (!core::CreatePatternHook(hooks[created].site, hooks[created].detour,
                                     hooks[created].original)) {
            break;
        }
    }
    if (created == std::size(hooks)) {
        return true;
    }
    for (size_t i = 0; i < created; ++i) {
        core::RemovePatternHook(hooks[i].site);
    }
    return false;
}

}  // namespace vehicle
