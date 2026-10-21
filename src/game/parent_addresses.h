#pragma once

#include "core/patch.h"
#include "core/pattern_hook.h"

#include <cstdint>

// Code that gives vanilla vehicles behaviour by model ID (companion of
// game/addresses.h). A new vehicle with a basedOn parent passes through
// these as its parent: the functions below run with the vehicle's model ID
// set to the parent's for the length of the call, and the switches below
// read the parent's ID. Each entry may also carry another plugin's jump.
namespace game {

using core::Site;

// CEntity::m_nModelIndex (int16).
constexpr size_t kEntityModel = 0x22;

// __thiscall on CVehicle, no arguments.
inline constexpr core::PatternSite kIsLawEnforcementVehicle = {
    "CVehicle::IsLawEnforcementVehicle", 0x6D2370, "0F BF 41 22 05 55 FE FF FF|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kUsesSiren = {"CVehicle::UsesSiren", 0x6D8470,
                                                 "0F BF 41 22 05 69 FE FF FF|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kGetPlaneGunsAutoAimAngle = {
    "CVehicle::GetPlaneGunsAutoAimAngle", 0x6D3E00,
    "0F BF 41 22 05 57 FE FF FF 3D 97|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kGetPlaneNumGuns = {
    "CVehicle::GetPlaneNumGuns", 0x6D3F30, "0F BF 41 22 05 57 FE FF FF 3D 97|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kGetPlaneGunsRateOfFire = {
    "CVehicle::GetPlaneGunsRateOfFire", 0x6D40E0, "51 8B 81 94 05 00 00 83 F8 04|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kFirePlaneGuns = {"CVehicle::FirePlaneGuns", 0x6D4D30,
                                                     "83 EC 5C 56 8B F1 E8|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kProcessWeapons = {"CVehicle::ProcessWeapons", 0x6E3950,
                                                      "83 EC 08 53 56 8B F1 8B 86|E9 ?? ?? ?? ??"};

// __thiscall on CVehicle, one stack argument.
inline constexpr core::PatternSite kGetPlaneOrdnanceRateOfFire = {
    "CVehicle::GetPlaneOrdnanceRateOfFire", 0x6D4590,
    "51 8B 81 94 05 00 00 83 F8 04|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kSetDriver = {"CVehicle::SetDriver", 0x6D16A0,
                                                 "83 EC 0C 53 56 8B F1 8B 8E|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kRemoveDriver = {"CVehicle::RemoveDriver", 0x6D1950,
                                                    "53 56 57 8B F9|E9 ?? ?? ?? ??"};

// __thiscall on CVehicle, two stack arguments (a CVector returned through a
// hidden pointer counts as the first).
inline constexpr core::PatternSite kGetPlaneGunsPosition = {
    "CVehicle::GetPlaneGunsPosition", 0x6D4290, "83 EC 18 66 8B 51 22|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kGetPlaneOrdnancePosition = {
    "CVehicle::GetPlaneOrdnancePosition", 0x6D46E0, "83 EC 0C 56 57 0F BF 79 22|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kSelectPlaneWeapon = {
    "CVehicle::SelectPlaneWeapon", 0x6D4900, "0F BF 41 22 05 57 FE FF FF 3D 97|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kFireUnguidedMissile = {
    "CVehicle::FireUnguidedMissile", 0x6D5110, "83 EC 4C 53 8B 5C 24 54|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kGetPlaneWeaponFiringStatus = {
    "CVehicle::GetPlaneWeaponFiringStatus", 0x6E3440, "83 EC 30 53 55 56 8B F1|E9 ?? ?? ?? ??"};

// CAutomobile::GetTowBarPos(CVector&, bool, CVehicle* attachTo), __thiscall;
// the vehicle and attachTo are both aliased.
inline constexpr core::PatternSite kGetTowBarPos = {
    "CAutomobile::GetTowBarPos", 0x6AF250, "66 8B 41 22 83 EC 0C 66 3D 0D 02|E9 ?? ?? ?? ??"};
// CTrailer::GetTowHitchPos(CVector&, bool, CVehicle* tower), __thiscall; only
// a distinct tower is aliased (the trailer's own model info gives the hitch).
inline constexpr core::PatternSite kGetTowHitchPos = {
    "CTrailer::GetTowHitchPos", 0x6CEEA0, "0F BF 41 22 8B 14 85 C8 B0 A9 00|E9 ?? ?? ?? ??"};

// CAEVehicleAudioEntity::Initialise(CEntity*) and ProcessAircraft
// (tVehicleParams&, whose vehicle is at 0x10), __thiscall on the entity.
inline constexpr core::PatternSite kAudioInitialise = {
    "CAEVehicleAudioEntity::Initialise", 0x4F7670, "51 8B 54 24 08 53 33 DB|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kAudioProcessAircraft = {
    "CAEVehicleAudioEntity::ProcessAircraft", 0x501C50, "56 6A 13 8B F1|E9 ?? ?? ?? ??"};
constexpr size_t kVehicleParamsVehicle = 0x10;

// __cdecl, the vehicle first: CCarAI::AddPoliceCarOccupants(CVehicle*, bool)
// (relocated: nop, then a jump), CRoadBlocks::GenerateRoadBlockPedsForCar
// (CVehicle*, int32, ePedType), CPopulation::AddPedInCar(CVehicle*, bool
// driver, int32, int32 seat, bool, bool).
inline constexpr core::PatternSite kAddPoliceCarOccupants = {
    "CCarAI::AddPoliceCarOccupants", 0x41C070, "90 E9 ?? ?? ?? ??|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kGenerateRoadBlockPedsForCar = {
    "CRoadBlocks::GenerateRoadBlockPedsForCar", 0x461170, "6A FF 68 07 7C 83 00|E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kAddPedInCar = {"CPopulation::AddPedInCar", 0x613A00,
                                                   "83 EC 18 53 56 57 8D 44|E9 ?? ?? ?? ??"};
// CDarkel::RegisterCarBlownUpByPlayer(CVehicle&, int32 player), __cdecl: the
// kill frenzy target check and the kill counter (RegisteredKills) by model.
inline constexpr core::PatternSite kRegisterCarBlownUpByPlayer = {
    "CDarkel::RegisterCarBlownUpByPlayer", 0x43DF20, "56 8B 74 24 08 56 E8|E9 ?? ?? ?? ??"};

// Model switches inside functions that must keep the vehicle's own model
// info. CAutomobile::PreRender picks the siren and roof lights: movsx
// eax,[esi+22h]; lea edi,[eax-407]. cBuoyancy::PreCalcSetup (boat bounds)
// and ProcessBuoyancyBoat (volume distribution): movsx eax,[edi+22h]; add
// eax,-446. PreCalcSetup for other vehicles: mov ax,[edi+22h]; cmp ax,1A1h.
inline constexpr auto kPreRenderSirenSwitch =
    Site("CAutomobile::PreRender siren switch", 0x6AB350,
         "\x0F\xBF\x46\x22\x8D\xB8\x69\xFE\xFF\xFF");
inline constexpr auto kPreCalcSetupBoatSwitch =
    Site("cBuoyancy::PreCalcSetup boat switch", 0x6C2C08, "\x0F\xBF\x47\x22\x05\x42\xFE\xFF\xFF");
inline constexpr auto kBuoyancyBoatSwitch =
    Site("cBuoyancy::ProcessBuoyancyBoat switch", 0x6C318E,
         "\x0F\xBF\x47\x22\x05\x42\xFE\xFF\xFF");
inline constexpr auto kPreCalcSetupOtherSwitch =
    Site("cBuoyancy::PreCalcSetup switch", 0x6C2D33, "\x66\x8B\x47\x22\x66\x3D\xA1\x01");

// SilentPatch's special vehicle features: the export that gives a model a
// feature by name, and the stock assignments of its SVF table (model ID,
// feature name), copied from the table SilentPatch builds in SVF.cpp,
// because it exports no way to ask which features a model has (its other
// exports register by model name, delete and disable stock entries).
constexpr char kRegisterSpecialVehicleFeature[] = "RegisterSpecialVehicleFeature";
struct SpecialFeature {
    int32_t model;
    const char* name;
};
inline constexpr SpecialFeature kStockSpecialFeatures[] = {
    {432, "RHINO_WHEELS"},    {511, "EXTRA_AILERONS1"}, {513, "EXTRA_AILERONS2"},
    {525, "TOWTRUCK_HOOK"},   {531, "TRACTOR_HOOK"},    {539, "VORTEX_EXHAUST"},
    {544, "FIRELA_LADDER"},   {574, "SWEEPER_BRUSHES"}, {582, "NEWSVAN_DISH"},
    {591, "DOUBLE_TRAILER"},  {603, "PHOENIX_FLUTTER"},
};

}  // namespace game
