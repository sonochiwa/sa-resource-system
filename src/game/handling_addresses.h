#pragma once

#include "core/patch.h"
#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// cHandlingDataMgr gHandlingDataMgr and the code that indexes its arrays by
// handling ID (companion of game/addresses.h). A model's handling ID is the
// byte at CVehicleModelInfo+0x4A; every reader loads it with movzx r,byte.
namespace game {

using core::Site;

constexpr uintptr_t kHandlingManager = 0xC2B9C8;
// m_aVehicleHandling[210] (0xE0 each), m_aBikeHandling[13] for IDs 162-174
// (0x40), m_aFlyingHandling[24] for 186-209 (0x58), m_aBoatHandling[12] for
// 175-186 (0x3C).
constexpr uintptr_t kVehicleHandling = 0xC2B9DC;
constexpr int32_t kVehicleHandlingCount = 210;
constexpr uintptr_t kBikeHandling = 0xC3719C;
constexpr int32_t kFirstBikeHandling = 162;
constexpr int32_t kLastBikeHandling = 174;
constexpr uintptr_t kFlyingHandling = 0xC374DC;
constexpr int32_t kFirstFlyingHandling = 186;
constexpr int32_t kLastFlyingHandling = 209;
constexpr uintptr_t kBoatHandling = 0xC37D1C;
constexpr int32_t kFirstBoatHandling = 175;
constexpr int32_t kLastBoatHandling = 186;
// Handling IDs pass through uint8 everywhere, so a record the game can reach
// has an ID below 256. GetHandlingId returns 210 for an unknown name.
constexpr int32_t kHandlingIdLimit = 256;
constexpr int32_t kUnknownHandlingId = 210;

// VehicleNames[210][14]: the handling.cfg identifiers by handling ID.
constexpr uintptr_t kHandlingNames = 0x8D3978;
constexpr size_t kHandlingNameSize = 14;

// CVehicleModelInfo::m_nHandlingId (int16).
constexpr size_t kModelInfoHandlingId = 0x4A;
// CVehicle::m_pHandlingData.
constexpr size_t kVehicleHandlingData = 0x384;
// CGarage::m_nType; the mod garages admit by handling flags: 36 lowriders
// only, 37 street racers only, 38 neither.
constexpr size_t kGarageType = 0x4C;
constexpr uint8_t kGarageLowRiders = 36;
constexpr uint8_t kGarageStreetRacers = 37;
constexpr uint8_t kGarageOtherCars = 38;
constexpr uint32_t kHandlingLowRider = 0x2000000;
constexpr uint32_t kHandlingStreetRacer = 0x4000000;

enum class Register : uint8_t { kEax, kEcx, kEdx, kEdi };

struct HandlingIndexSite {
    core::CodeSite site;
    Register reg;
};

// imul r,r,0E0h: the byte offset of a vehicle record, to which the code
// adds 0xC2B9DC (or gHandlingDataMgr+0x14 in the manager's own methods)
// directly or as a field displacement.
inline constexpr HandlingIndexSite kHandlingIndexSites[] = {
    {Site("script command: car is a lowrider", 0x478510, "\x69\xC9\xE0\x00\x00\x00"),
     Register::kEcx},
    {Site("script command: car is a street racer", 0x47855D, "\x69\xC0\xE0\x00\x00\x00"),
     Register::kEax},
    {Site("script command: car model value", 0x47AEAE, "\x69\xD2\xE0\x00\x00\x00"),
     Register::kEdx},
    {Site("CVehicleModelInfo::SetVehicleComponentFlags", 0x4C7C1F,
          "\x69\xFF\xE0\x00\x00\x00"),
     Register::kEdi},
    {Site("CVehicleModelInfo::GetMaximumNumberOfPassengersFromNumberOfDoors", 0x4C89C3,
          "\x69\xC0\xE0\x00\x00\x00"),
     Register::kEax},
    {Site("CVehicleModelInfo::PreprocessHierarchy", 0x4C8E76, "\x69\xC0\xE0\x00\x00\x00"),
     Register::kEax},
    {Site("cHandlingDataMgr::HasFrontWheelDrive", 0x6A0485, "\x69\xC0\xE0\x00\x00\x00"),
     Register::kEax},
    {Site("cHandlingDataMgr::HasRearWheelDrive", 0x6A04B5, "\x69\xC0\xE0\x00\x00\x00"),
     Register::kEax},
    {Site("CAutomobile::DebugCode", 0x6A2FCC, "\x69\xC9\xE0\x00\x00\x00"), Register::kEcx},
    {Site("CAutomobile::CAutomobile", 0x6B0B9C, "\x69\xC0\xE0\x00\x00\x00"), Register::kEax},
    {Site("CAutomobile::ProcessControl rear drive", 0x6B2D20, "\x69\xD2\xE0\x00\x00\x00"),
     Register::kEdx},
    {Site("CAutomobile::ProcessControl front drive", 0x6B2D42, "\x69\xC9\xE0\x00\x00\x00"),
     Register::kEcx},
    {Site("CBike::CBike", 0x6BF51B, "\x69\xC9\xE0\x00\x00\x00"), Register::kEcx},
    {Site("CBoat::DebugCode", 0x6F0D51, "\x69\xC0\xE0\x00\x00\x00"), Register::kEax},
    {Site("CBoat::CBoat", 0x6F2A25, "\x69\xC0\xE0\x00\x00\x00"), Register::kEax},
    {Site("CTrain::CTrain", 0x6F608F, "\x69\xC0\xE0\x00\x00\x00"), Register::kEax},
};
constexpr size_t kHandlingIndexSize = 6;

// add r,0C3491Ch after shl r,6: m_aBikeHandling minus 162 records.
inline constexpr HandlingIndexSite kBikeIndexSites[] = {
    {Site("CBike::CBike bike record", 0x6BF52A, "\x05\x1C\x49\xC3\x00"), Register::kEax},
    {Site("CQuadBike::CQuadBike bike record", 0x6CE3CD, "\x81\xC1\x1C\x49\xC3\x00"),
     Register::kEcx},
};
constexpr uint32_t kBikeIndexShift = 6;
constexpr uintptr_t kBikeIndexBase = 0xC3491C;

// cHandlingDataMgr::GetFlyingPointer(uint8) and GetBoatPointer(uint8),
// __thiscall; entry 0 for IDs outside the flying or boat range.
inline constexpr core::PatternSite kGetFlyingPointer = {
    "cHandlingDataMgr::GetFlyingPointer", 0x6F52D0, "8A 44 24 04 3C BA|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kGetBoatPointer = {
    "cHandlingDataMgr::GetBoatPointer", 0x6F5300, "8A 44 24 04 3C AF|E9 ?? ?? ?? ??"};
// The mod garage check (CGarage method at 0x447720, relocated by Hoodlum:
// the entry jumps into .HOODLUM, where the body indexes the vehicle records
// with the model's handling ID).
inline constexpr core::PatternSite kModGarageAdmits = {"CGarage mod garage vehicle check",
                                                       0x447720, "E9 ?? ?? ?? ??"};

// cHandlingDataMgr::ConvertDataToGameUnits(tHandlingData*) and
// ConvertBikeDataToGameUnits(tBikeHandlingData*), __thiscall on the manager.
inline constexpr core::PatternSite kConvertDataToGameUnits = {
    "cHandlingDataMgr::ConvertDataToGameUnits", 0x6F5080, "51 8B 4C 24 08 D9 05 B4 B9 C2 00"};
inline constexpr core::PatternSite kConvertBikeDataToGameUnits = {
    "cHandlingDataMgr::ConvertBikeDataToGameUnits", 0x6F5290, "8B 44 24 04 D9 40 14"};

}  // namespace game
