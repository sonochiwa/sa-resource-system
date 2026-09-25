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

// The frame name the loader writes for a node with a role. For role nodes
// with a state or lod, the stem of the pivot plus the suffix.
bool FrameNameForRole(VehicleClass vehicleClass, const PartRole& part, std::string& name,
                      std::string& error);

// "_ok", "_dam" or "_vlo" for a state or lod value.
std::string StateSuffix(const PartRole& part);

// Whether the loader rewrites a node name without role to node<N> (spec 3.4):
// too long for a frame name, holding a suffix or prefix the engine tests, or
// equal to a name of the class tables.
bool LoaderRewritesName(const std::string& name, VehicleClass vehicleClass);

}
