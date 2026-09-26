#pragma once

#include <cstddef>
#include <string>

// The vehicle class tables of format.md 5.2 to 5.4: the frame names, IDs and
// flags of the exe's ms_vehicleDescs tables with the roles that replace them.
namespace vehicle {

// eVehicleType order, as CVehicleModelInfo::m_nVehicleType stores it.
enum class VehicleClass {
    kAutomobile,
    kMonsterTruck,
    kQuad,
    kHeli,
    kPlane,
    kBoat,
    kTrain,
    kRcHeli,
    kRcPlane,
    kBike,
    kBmx,
    kTrailer,
};

struct PivotEntry {
    const char* frame;
    const char* role;
    const char* side;
    int index;
    const char* motion;
    // Frame ID; 0 for parts without one (boat hull, train chassis).
    int id;
    bool damageable;
    // The wheel whose members the engine clones onto the other wheels.
    bool mainWheel;
    // Child frame of a group without state and lod ("wheel", "chassis"), or
    // nullptr when that group sits on the pivot frame.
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

template <typename T>
struct Table {
    const T* entries;
    size_t count;
    const T* begin() const { return entries; }
    const T* end() const { return entries + count; }
};

// asset.json vehicleType.
bool ClassFromManifest(const std::string& vehicleType, VehicleClass& vehicleClass);

Table<PivotEntry> Pivots(VehicleClass vehicleClass);
Table<DummyEntry> Dummies(VehicleClass vehicleClass);
Table<UpgradeMountEntry> UpgradeMounts(VehicleClass vehicleClass);
// Classes whose exe table has the extra1..extra6 block.
bool HasExtras(VehicleClass vehicleClass);
// Classes whose extras CVehicleModelInfo::CreateInstance attaches to the
// clump root instead of frame ID 1.
bool ExtrasUnderRoot(VehicleClass vehicleClass);
// Classes whose render callbacks test the windscreen name prefix.
bool UsesAlphaPrefix(VehicleClass vehicleClass);

}  // namespace vehicle
