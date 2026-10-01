#pragma once

#include "model/extras.h"
#include "vehicle/vehicle_classes.h"

#include <string>

// Frame names the loader writes (format.md 3.4, 5.1 to 5.4). The stock
// SetClump path finds parts by these names and gives atomics their render
// path and damage state by the suffixes and prefixes in them.
namespace vehicle {

// The class table entry of a part role node (state and lod ignored), or nullptr.
const PivotEntry* FindPivot(VehicleClass vehicleClass, const model::NodeExtras& extras);

// The frame name of a role node: a part's pivot, a dummy, an upgrade mount
// or an extra. False for a role the class table does not have.
bool RoleFrameName(VehicleClass vehicleClass, const model::NodeExtras& extras, std::string& name);

// "_ok" or "_dam" for the state, then "_vlo" for the lod.
std::string StateSuffix(const std::string& state, const std::string& lod);

// The canonical frame of a part's member group: the pivot itself, "wheel"
// or "chassis" for a group without state and lod, else the pivot stem plus
// the suffixes; an alpha group gets the windscreen prefix. False, with the
// reason, when the name is longer than 23 characters.
bool MemberFrameName(const PivotEntry& pivot, const std::string& state, const std::string& lod,
                     bool alpha, std::string& name, std::string& error);

// The frame name of a role-less frame node: its glTF name without Blender's
// suffix plus the suffixes, with the windscreen prefix for renderPath alpha,
// and with "~" in front when the engine would take it for a frame of its
// table or a render prefix (windscreen without renderPath alpha, the rotor
// prefixes of helicopters). False, with the reason, for a name holding _ok,
// _dam or _vlo, which the engine reads as state and lod, and for one longer
// than 23 characters (format.md 5.4).
bool RolelessFrameName(const char* gltfName, const std::string& state, const std::string& lod,
                       bool alpha, VehicleClass vehicleClass, std::string& name,
                       std::string& error);

}  // namespace vehicle
