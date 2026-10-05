#pragma once

#include "model/extras.h"
#include "vehicle/vehicle_classes.h"

#include <string>

// Vehicle frame names (format.md 5.4, 7.1 to 7.4): the names the loader
// writes for nodes and the names the converter gives vanilla frames. The game
// reads a vehicle frame's name only in CVehicleModelInfo::SetClump (0x4C95C0):
// the table lookups find parts, dummies, mounts and extras by it, and the
// render callbacks give each atomic its render path and damage state by the
// substrings and the prefix in its frame's name.
namespace vehicle {

// Put in front of a role-less frame name the engine would take for a table
// name or a render prefix; it keeps the name the node's own and does not
// depend on the node's place in the glb.
constexpr char kDistinctPrefix = '~';

// The class table entry of a part role node (state and lod ignored), or nullptr.
const PivotEntry* FindPivot(VehicleClass vehicleClass, const model::NodeExtras& extras);

// The frame name of a role node: a part's pivot, a dummy, an upgrade mount
// or an extra. False for a role the class table does not have.
bool RoleFrameName(VehicleClass vehicleClass, const model::NodeExtras& extras, std::string& name);

// The state and lod the engine reads from the name of an atomic's frame:
// "damaged" when it holds "_dam", else "ok" when it holds "_ok"
// (CVehicleModelInfo::HideDamagedAtomicCB, strstr at 0x4C7738 and 0x4C7767),
// and "vlo" when it holds "_vlo" (strstr in every render callback:
// SetAtomicRendererCB at 0x4C77F7, _RealHeli 0x4C78BE, _Plane 0x4C7944,
// _Boat 0x4C79E6, _Train 0x4C7AB4). Case-sensitive, anywhere in the name.
void ReadStateAndLod(const std::string& name, std::string& state, std::string& lod);

// "_ok" or "_dam" for the state, then "_vlo" for the lod.
std::string StateSuffix(const std::string& state, const std::string& lod);

// The windscreen prefix that SetAtomicRendererCB and
// SetAtomicRendererCB_RealHeli test with strncmp (0x4C7835, 0x4C78FC) to give
// an atomic the alpha pass, on classes where UsesAlphaPrefix holds.
bool HasAlphaPrefix(const std::string& name);

// The pivot name without "_dummy", and without "_ok" for exhaust_ok and
// windscreen_hi_ok: the stem the vanilla member frames of a part extend with
// the suffixes.
std::string PivotStem(const PivotEntry& pivot);

// The canonical frame of a part's member group: the pivot itself, "wheel"
// or "chassis" for a group without state and lod, else the pivot stem plus
// the suffixes; an alpha group gets the windscreen prefix. False, with the
// reason, when the name is longer than 23 characters.
bool MemberFrameName(const PivotEntry& pivot, const std::string& state, const std::string& lod,
                     bool alpha, std::string& name, std::string& error);

// The frame name of a role-less frame node: its glTF name without Blender's
// suffix, followed by the suffix of the state when the engine reads no state
// from the name and by "_vlo" when it reads no lod, so that the engine reads
// exactly the node's state and lod; with the windscreen prefix for
// renderPath alpha, and with "~" in front when the engine would take it for
// a frame of its table or a render prefix (windscreen without renderPath
// alpha). False, with the reason, when the engine would read another state or
// lod from the name than the node has, and for a name longer than 23
// characters.
bool RolelessFrameName(const char* gltfName, const std::string& state, const std::string& lod,
                       bool alpha, VehicleClass vehicleClass, std::string& name,
                       std::string& error);

// The glTF name the converter gives a role-less vanilla frame whose name the
// engine reads as state and lod: the name without its trailing state and lod
// suffixes when RolelessFrameName gives those back, else the name itself.
std::string VanillaNodeName(const std::string& frame, const std::string& state,
                            const std::string& lod);

}  // namespace vehicle
