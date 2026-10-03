#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// Debug autotests only: the upgrade parity test and the mod garage and
// garage car checks of the content test (companion of
// game/upgrade_addresses.h). Each function is verified before a test
// calls it.
namespace game {

// CStreaming::RequestVehicleUpgrade(int32 model, int32 flags): requests the
// part and its linked partner (a jump into the relocated body).
inline constexpr core::PatternSite kRequestVehicleUpgrade = {
    "CStreaming::RequestVehicleUpgrade", 0x408C70, "E9 ?? ?? ?? ??"};
// CVehicle::AddVehicleUpgrade(int32 model), __thiscall: fits a loaded part
// and its partner. push ebx; mov ebx,[esp+8]; push esi
inline constexpr core::PatternSite kAddVehicleUpgrade = {
    "CVehicle::AddVehicleUpgrade", 0x6E3290, "53 8B 5C 24 08 56 8B 34 9D C8 B0 A9 00"};
// srand(uint32 seed) of the game's CRT: sets the per-thread state rand()
// (0x821B1E) advances. Spawning a car draws from it: CAutomobile::CAutomobile
// fits hydraulics to a HYDRAULIC_GEOM car when rand() & 3 is 0 (0x6B0BB7),
// and CVehicleModelInfo::ChooseComponent picks the extras through
// CGeneral::GetRandomNumberInRange (0x4C7FB0, 0x407180). call _getptd;
// mov ecx,[esp+4]; mov [eax+14h],ecx; ret
inline constexpr core::PatternSite kSeedRandom = {"srand", 0x821B11,
                                                  "E8 ?? ?? ?? ?? 8B 4C 24 04 89 48 14 C3"};
// CShopping::Buy(uint32 key, int32 extra): what a garage menu's purchase
// runs; for car mods it fits the part on the player's vehicle.
// CShopping::GetPrice(uint32 key): the price with the area multiplier.
inline constexpr core::PatternSite kShopBuy = {"CShopping::Buy", 0x49BF70,
                                               "8B 15 CC A7 A9 00 83 EC 08"};
inline constexpr core::PatternSite kShopGetPrice = {"CShopping::GetPrice", 0x49AD50,
                                                    "8B 15 CC A7 A9 00 56 33 C0"};
// CShopping::ms_shopLoaded (char[24]); LoadShop does nothing for the shop
// already loaded.
constexpr uintptr_t kShopLoaded = 0xA9A7D8;
// TheText, the CText CText::Get reads.
constexpr uintptr_t kTheText = 0xC1B340;

// CStoredCar::StoreCar(CVehicle*), __thiscall. push ebx; push esi; mov
// esi,[esp+0Ch]; mov ax,[esi+22h]
inline constexpr core::PatternSite kStoreCar = {"CStoredCar::StoreCar", 0x449760,
                                                "53 56 8B 74 24 0C 66 8B 46 22"};
// CGarages::aCarsInSafeHouse[20][4] of CStoredCar (0x40 bytes, uint16
// m_wModelIndex at 0x12), saved in the GARAGES block.
constexpr uintptr_t kCarsInSafeHouse = 0x96ABD8;
constexpr size_t kSafeHouseCount = 20;
constexpr size_t kCarsPerSafeHouse = 4;
constexpr size_t kStoredCarSize = 0x40;
constexpr size_t kStoredCarModel = 0x12;

// CPed::bInVehicle (bit 0x100 of the flags at 0x46C) and CPed::m_pVehicle:
// FindPlayerVehicle returns the player's m_pVehicle while the bit is set.
constexpr size_t kPedFlags = 0x46C;
constexpr uint32_t kPedInVehicle = 0x100;
constexpr size_t kPedVehicle = 0x58C;

// CVehicle::m_anUpgrades (int16[15], -1 unused): the fitted parts.
constexpr size_t kVehicleUpgrades = 0x43A;
constexpr size_t kVehicleUpgradeCount = 15;

}  // namespace game
