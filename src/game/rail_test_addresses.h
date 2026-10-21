#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

namespace game {

// CTrain::CreateMissionTrain(CVector, bool, uint32, CTrain**, CTrain**,
// int32 node, int32 track, bool mission), __cdecl.
inline constexpr core::PatternSite kCreateMissionTrain = {
    "CTrain::CreateMissionTrain", 0x6F7550, "6A FF 68 3B 8B 84 00 64 A1 00 00 00 00"};
// CTrain::FindClosestTrackNode(CVector, int32* track), __cdecl.
inline constexpr core::PatternSite kClosestTrainNode = {
    "CTrain::FindClosestTrackNode", 0x6F6BD0, "83 EC 20 53 8B 5C 24 34 55 56 57"};
// CTrain's first native formation: Freight with four freight flatbeds.
constexpr uintptr_t kTrainFormations = 0x8D44F8;
inline constexpr int32_t kFreightFormation[] = {537, 569, 569, 569, 569};
constexpr size_t kTrainFormationSlots = 16;
// CTrain's four track counts, node arrays and total track lengths.
constexpr uintptr_t kTrainTrackCounts = 0xC38014;
constexpr uintptr_t kTrainTrackNodes = 0xC38024;
constexpr uintptr_t kTrainTrackLengths = 0xC37FEC;
constexpr size_t kTrainTrackCount = 4;
// CTrain's native vtable and runtime fields, verified against ProcessControl
// and CreateMissionTrain; the common CVehicle gas pedal is not used here.
constexpr uintptr_t kTrainVtable = 0x872370;
constexpr size_t kTrainSpeed = 0x5A4;
constexpr size_t kTrainRailDistance = 0x5A8;
constexpr size_t kTrainGas = 0x5B0;
constexpr size_t kTrainFlags = 0x5B8;
constexpr uint16_t kTrainOffRails = 0x100;
constexpr size_t kTrainTrackId = 0x5C0;
constexpr size_t kTrainPrevious = 0x5D0;
constexpr size_t kTrainNext = 0x5D4;

}  // namespace game
