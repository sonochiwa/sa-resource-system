#pragma once

#include <string>
#include <vector>

// The vehicle role tables of the format (spec section 5): which vanilla frame
// names each vehicle class knows, and the role, side, index and motion that
// replace them. The converter maps names to roles; the verifier maps roles
// back to names.
namespace convert {

enum class VehicleClass {
    Automobile,
    MonsterTruck,
    Quad,
    Heli,
    Plane,
    Boat,
    Train,
    RcHeli,
    RcPlane,
    Bike,
    Bmx,
    Trailer,
};

// A node's GTA identity as written to extras.gtasa. Empty strings and a zero
// index mean the key is absent.
struct PartRole {
    std::string role;
    std::string side;
    int index = 0;
    std::string motion;
    std::string dummy;
    std::string upgradeSlot;
    std::string state;
    std::string lod;
};

struct PivotEntry {
    const char* frame;
    const char* role;
    const char* side;
    int index;
    const char* motion;
    // Frame ID in the exe table; 0 for parts without one (boat hull, train chassis).
    int id;
    bool damageable;
    // The wheel whose mesh the engine clones to the other wheels.
    bool mainWheel;
    // Child frame the loader creates for the part's mesh ("wheel", "chassis"),
    // or nullptr when the mesh sits on the pivot frame.
    const char* meshFrame;
};

struct DummyEntry {
    const char* frame;
    const char* dummy;
};

struct UpgradeMountEntry {
    const char* frame;
    const char* slot;
    bool damaged;
};

// vehicles.ide type column (car, mtruck, ...) and manifest vehicleType.
bool VehicleClassFromIdeType(const std::string& ideType, VehicleClass& vehicleClass);
bool VehicleClassFromManifest(const std::string& vehicleType, VehicleClass& vehicleClass);
const char* ManifestVehicleType(VehicleClass vehicleClass);

const std::vector<PivotEntry>& PivotTable(VehicleClass vehicleClass);
const std::vector<DummyEntry>& DummyTable(VehicleClass vehicleClass);
const std::vector<UpgradeMountEntry>& UpgradeMountTable(VehicleClass vehicleClass);
// Classes whose exe table has the extra1..extra6 block.
bool HasExtras(VehicleClass vehicleClass);

// Name lookups compare case-insensitively, as the engine's frame search does.
const PivotEntry* FindPivotByFrame(VehicleClass vehicleClass, const std::string& frame);
const PivotEntry* FindPivotByRole(VehicleClass vehicleClass, const PartRole& part);
const DummyEntry* FindDummyByFrame(VehicleClass vehicleClass, const std::string& frame);
const UpgradeMountEntry* FindUpgradeMountByFrame(VehicleClass vehicleClass,
                                                 const std::string& frame);
// extra1..extra6 -> 1..6, else 0.
int ExtraNumber(const std::string& frame);

// The pivot name without "_dummy", and without "_ok" for exhaust_ok and
// windscreen_hi_ok: the stem that member frames extend with _ok, _dam, _vlo.
std::string PivotStem(const PivotEntry& pivot);

// The frame name the loader writes for a role node: the pivot name of a
// part (state and lod ignored), a dummy, an upgrade mount or an extra.
bool FrameNameForRole(VehicleClass vehicleClass, const PartRole& part, std::string& name,
                      std::string& error);

// "_ok" or "_dam" for the state, then "_vlo" for the lod.
std::string StateSuffix(const std::string& state, const std::string& lod);

// The canonical frame of a part's member group (format.md 5.1): the pivot
// itself, "wheel" or "chassis" for a group without state and lod, else the
// pivot stem plus the suffixes; an alpha group gets the windscreen prefix,
// or windscreen_n<pivotNode> plus the suffixes when that is too long.
std::string MemberFrameName(const PivotEntry& pivot, const std::string& state,
                            const std::string& lod, bool alpha, int pivotNode);

// The frame name the loader writes for a role-less frame node (format.md
// 3.4): the base name plus the suffixes, node<N> when the base holds a
// convention the engine tests or the name is too long or a table name.
std::string RolelessFrameName(const std::string& base, const std::string& state,
                              const std::string& lod, bool alpha, int node,
                              VehicleClass vehicleClass);

}
