#pragma once

#include <cstddef>
#include <string>

// The vehicle class tables of format.md 7.2 to 7.4: the frame names, IDs and
// flags of the exe's ms_vehicleDescs tables with the roles that replace them.
// The loader names frames from roles with them, the converter maps vanilla
// frame names to roles with them.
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

// vehicles.ide type column (car, mtruck, ...), compared case-insensitively.
bool ClassFromIdeType(const std::string& ideType, VehicleClass& vehicleClass);
// The data's vehicleType, and the vehicleType of a class.
bool ClassFromVehicleType(const std::string& vehicleType, VehicleClass& vehicleClass);
const char* VehicleTypeName(VehicleClass vehicleClass);

Table<PivotEntry> Pivots(VehicleClass vehicleClass);
Table<DummyEntry> Dummies(VehicleClass vehicleClass);
Table<UpgradeMountEntry> UpgradeMounts(VehicleClass vehicleClass);
// Classes whose exe table has the extra1..extra6 block.
bool HasExtras(VehicleClass vehicleClass);
// Classes whose extras CVehicleModelInfo::CreateInstance (0x4C9680) attaches
// to the clump root instead of frame ID 1.
bool ExtrasUnderRoot(VehicleClass vehicleClass);
// Classes whose render callbacks test the windscreen name prefix
// (SetAtomicRendererCB and SetAtomicRendererCB_RealHeli); the plane, boat
// and train callbacks decide the alpha pass by material alpha only.
bool UsesAlphaPrefix(VehicleClass vehicleClass);

// The table entry of a frame name, or nullptr. The engine compares names
// case-insensitively (_stricmp in CClumpModelInfo::FindFrameFromNameCB at
// 0x4C52B4 and FindFrameFromNameWithoutIdCB at 0x4C5311).
const PivotEntry* FindPivotByFrame(VehicleClass vehicleClass, const std::string& frame);
const DummyEntry* FindDummyByFrame(VehicleClass vehicleClass, const std::string& frame);
const UpgradeMountEntry* FindUpgradeMountByFrame(VehicleClass vehicleClass,
                                                 const std::string& frame);
// extra1..extra6 -> 1..6, else 0.
int ExtraNumber(const std::string& frame);
// A part, dummy, mount or extra name of the class.
bool IsTableName(VehicleClass vehicleClass, const std::string& frame);

}  // namespace vehicle
