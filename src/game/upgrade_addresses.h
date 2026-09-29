#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// Vehicle upgrade parts, their tables and the mod garage shops (companion
// of game/addresses.h). Each pattern's first form is the original entry;
// "E9 ?? ?? ?? ??" accepts the jump of a Hoodlum-relocated entry or of a
// plugin loaded earlier.
namespace game {

// CVehicleModelInfo::LoadVehicleUpgrades(): reads data\carmods.dat into the
// tables below. SetupCommonData calls it once, after MatchAllModelStrings
// and before CStreaming::Init2. sub esp,18h; push ebx; push esi; push edi
inline constexpr core::PatternSite kLoadVehicleUpgrades = {
    "CVehicleModelInfo::LoadVehicleUpgrades", 0x5B65A0,
    "83 EC 18 53 56 57 68 ?? ?? ?? ??|E9 ?? ?? ?? ??"};

// CVehicleModelInfo::ms_linkedUpgrades: int16 m_anUpgrade1[30],
// m_anUpgrade2[30], uint32 m_nLinksCount. FindOtherUpgrade searches both.
constexpr uintptr_t kLinkedUpgrades = 0xB4E6D8;
constexpr size_t kLinkedUpgradeSecond = 0x3C;
constexpr size_t kLinkedUpgradeCount = 0x78;
// CVehicleModelInfo::ms_upgradeWheels (int16[4][15]) and
// ms_numWheelUpgrades (int16[4]); a vehicle offers the set its IDE wheel
// upgrade class names.
constexpr uintptr_t kUpgradeWheels = 0xB4E3F8;
constexpr uintptr_t kWheelUpgradeCounts = 0xB4E470;
constexpr size_t kWheelSetCount = 4;
constexpr size_t kWheelSetSize = 15;
// CVehicleModelInfo::m_anUpgrades (int16[18]): the parts a vehicle takes,
// which IsValidModForVehicle and the mod garage script (opcode 06E5, first
// 16 entries) read.
constexpr size_t kVehicleUpgradeList = 0x2D6;
constexpr size_t kVehicleUpgradeListSize = 18;
// CBaseModelInfo::m_nFlags (uint16) of an upgrade part: bUsesVehDummy
// (0x100, the part replaces a vehicle part), CarMod (bits 10-14) and
// bUseCommonVehicleDictionary (0x8000).
constexpr size_t kModelInfoFlags = 0x12;
constexpr uint16_t kFlagUsesVehicleDummy = 0x100;
constexpr uint16_t kFlagCarModMask = 0x7C00;
constexpr uint16_t kFlagCarModShift = 10;
constexpr uint16_t kFlagCommonVehicleTxd = 0x8000;
// CVehicleModelInfo::m_nWheelUpgradeClass (int8).
constexpr size_t kVehicleWheelUpgradeClass = 0x4F;

// CShopping. LoadStats(): the keys and stat changes of every price line,
// read once in CShopping::Init; sub esp,10h; push ebx; push edi.
inline constexpr core::PatternSite kShopLoadStats = {"CShopping::LoadStats", 0x49B6A0,
                                                     "83 EC 10 53 57 68|E9 ?? ?? ?? ??"};
// LoadPrices(const char* section): the prices of one shopping.dat price
// section; push esi; push edi; mov edi,[esp+0Ch].
inline constexpr core::PatternSite kShopLoadPrices = {"CShopping::LoadPrices", 0x49B8D0,
                                                      "56 57 8B 7C 24 0C 57 E8|E9 ?? ?? ?? ??"};
// LoadShop(const char* shop): the items of one shop, car mods filtered by
// IsValidModForVehicle for the player's vehicle; sub esp,20h; push esi.
inline constexpr core::PatternSite kShopLoadShop = {"CShopping::LoadShop", 0x49BBE0,
                                                    "83 EC 20 56 8B 74 24 28|E9 ?? ?? ?? ??"};
// IsValidModForVehicle(uint32 model, CVehicle*) (a jump into the relocated
// body) and FindPlayerVehicle(int32 player, bool includeRemote).
inline constexpr core::PatternSite kIsValidModForVehicle = {"IsValidModForVehicle", 0x49B010,
                                                            "E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kFindPlayerVehicle = {"FindPlayerVehicle", 0x56E0D0,
                                                         "8B 44 24 04 85 C0 7D 07"};
// CShopping::ms_keys (uint32[560]), ms_statModifiers (int8 stat, int8 change,
// twice per item), ms_bHasBought (bool[560]) and ms_numBuyableItems.
constexpr uintptr_t kShopKeys = 0xA97D90;
constexpr uintptr_t kShopStatModifiers = 0xA974D0;
constexpr uintptr_t kShopBought = 0xA972A0;
constexpr uintptr_t kShopKeyCount = 0xA9A310;
constexpr size_t kShopKeyCapacity = 560;
constexpr size_t kShopStatModifierSize = 4;
// CShopping::ms_prices (ItemPrice[300] of 0x18 bytes: uint32 key, uint32
// price, two extra words, char nameTag[8]), ms_numPrices and
// ms_priceSectionLoaded (1 = CarMods).
constexpr uintptr_t kShopPrices = 0xA986F0;
constexpr uintptr_t kShopPriceCount = 0xA9A7CC;
constexpr uintptr_t kShopPriceSection = 0xA9A7C8;
constexpr size_t kShopPriceCapacity = 300;
constexpr size_t kShopPriceSize = 0x18;
constexpr size_t kShopPricePrice = 0x04;
constexpr size_t kShopPriceNameTag = 0x10;
constexpr size_t kShopNameTagSize = 8;
constexpr int32_t kPriceSectionCarMods = 1;
// CShopping::ms_shopContents (uint32[300]) and ms_numItemsInShop.
constexpr uintptr_t kShopContents = 0xA9A318;
constexpr uintptr_t kShopItemCount = 0xA9A7F0;
constexpr size_t kShopContentCapacity = 300;

// CText::Get(const char* key), __thiscall on TheText: the GXT string of a
// key, an empty one when the key is unknown. sub esp,20h; push esi; push edi
inline constexpr core::PatternSite kTextGet = {"CText::Get", 0x6A0050,
                                               "83 EC 20 56 57 8B 7C 24 2C|E9 ?? ?? ?? ??"};

// CStoredCar::RestoreCar(), __thiscall: requests the upgrade models the
// stored car lists and returns null until they are loaded. The SEH prologue
// push -1; push 837993h.
inline constexpr core::PatternSite kRestoreCar = {"CStoredCar::RestoreCar", 0x447E40,
                                                  "6A FF 68 93 79 83 00|E9 ?? ?? ?? ??"};
// CStoredCar::m_awCarMods (int16[15], -1 unused).
constexpr size_t kStoredCarMods = 0x14;
constexpr size_t kStoredCarModCount = 15;

}  // namespace game
