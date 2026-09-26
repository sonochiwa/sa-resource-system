#pragma once

#include "core/patch.h"
#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// Tables and checks sized for the vanilla model IDs (companion of
// game/addresses.h), which a model ID above them would overrun.
namespace game {

using core::Site;

// VehicleAudioSettings: 232 entries of 0x24 bytes for models 400-631; 612-631
// are silent (AE_NO_VEHICLE). Both readers index it by model - 400 with
// lea esi,[esi*4+VehicleAudioSettings], whose displacement starts 3 bytes in.
constexpr uintptr_t kVehicleAudioSettings = 0x860AF0;
constexpr size_t kVehicleAudioEntrySize = 0x24;
constexpr int32_t kVehicleAudioFirstModel = 400;
constexpr int32_t kVehicleAudioEntryCount = 232;
constexpr int32_t kVehicleAudioSilentModel = 612;
constexpr size_t kVehicleAudioDisplacement = 3;
inline constexpr core::CodeSite kVehicleAudioReaders[] = {
    Site("GetVehicleAudioSettings table", 0x4F5C23, "\x8D\x34\xB5\xF0\x0A\x86\x00"),
    Site("CAEVehicleAudioEntity::Initialise table", 0x4F77CA, "\x8D\x34\xB5\xF0\x0A\x86\x00"),
};

// CDarkel::RegisteredKills: int16[800][2] by model and player. The two
// writers count with inc word [eax*2+RegisteredKills], eax = model * 2 +
// player; the query, reset and total run in relocated Hoodlum code and are
// hooked at their entries.
constexpr uintptr_t kRegisteredKills = 0x969A50;
constexpr int32_t kRegisteredKillModels = 800;
inline constexpr core::CodeSite kKillCounters[] = {
    Site("CDarkel::RegisterKillByPlayer kill count", 0x43DE6C,
         "\x66\xFF\x04\x45\x50\x9A\x96\x00"),
    Site("CDarkel::RegisterCarBlownUpByPlayer kill count", 0x43DF5B,
         "\x66\xFF\x04\x45\x50\x9A\x96\x00"),
};
inline constexpr core::PatternSite kQueryModelsKilledByPlayer = {
    "CDarkel::QueryModelsKilledByPlayer", 0x43D6C0, "E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kResetModelsKilledByPlayer = {
    "CDarkel::ResetModelsKilledByPlayer", 0x43D6A0, "E9 ?? ?? ?? ??"};
inline constexpr core::PatternSite kFindTotalPedsKilledByPlayer = {
    "CDarkel::FindTotalPedsKilledByPlayer", 0x43D6E0, "E9 ?? ?? ?? ??"};

// The last vehicle ID two checks accept (MODEL_VEHICLE_LAST in the SA 1.0
// build, 630): cmp ecx,276h in CTheCarGenerators::CreateCarGenerator and
// push 276h, the upper bound of the name search in
// CVehicleModelInfo::AssignRemapTxd. The immediates start 2 and 1 bytes in.
inline constexpr auto kCarGeneratorModelCheck =
    Site("CTheCarGenerators::CreateCarGenerator model check", 0x6F31B1,
         "\x81\xF9\x76\x02\x00\x00");
inline constexpr auto kRemapTxdModelRange =
    Site("CVehicleModelInfo::AssignRemapTxd model range", 0x4C93C2, "\x68\x76\x02\x00\x00");
constexpr size_t kCarGeneratorCheckImmediate = 2;
constexpr size_t kRemapRangeImmediate = 1;
constexpr uint32_t kLastModelId = 19999;

}  // namespace game
