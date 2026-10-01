#pragma once

#include "core/json.h"
#include "registry/asset.h"

#include <string>
#include <vector>

// The handling rules of format.md 7.7, decided from the manifests alone, so
// the game and ResourceConverter validate reach the same result. Every
// vehicle's IDE column names a handling.cfg line: CFileLoader::
// LoadVehicleObject (0x5B6F30) looks it up with cHandlingDataMgr::
// GetHandlingId (0x6F4FD0), which returns 210, past the line table, for a
// name it lacks. A new vehicle's records are converted to game units as
// those of that line (cHandlingDataMgr::ConvertDataToGameUnits, 0x6F5080,
// reads the record's ID: 38 for RC Bandit speeds, 162-174 for two-wheeler
// reverse speed), so a new vehicle needs a line: its legacyName, or the
// line of its basedOn vehicle.
namespace registry {

// Reads the groups of a manifest's handling object into their digests. A
// group that is present but lacks a key or holds an unusable value rejects
// the manifest: the handling.cfg parser has no default for a column.
bool ReadHandlingDigests(const core::JsonValue& handling, HandlingDigests& digests,
                         std::string& error);

// Names the handling line of every vehicle (the IDE column of a new one)
// and decides its HandlingUse. A vehicle the rules reject loses its IDs, as
// the other registry checks do, and a note says why.
void PlanHandling(std::vector<Asset>& assets, std::vector<std::string>& notes);

}  // namespace registry
