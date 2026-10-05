#pragma once

#include "converter/verify/engine_state.h"
#include "vehicle/vehicle_classes.h"

#include <cstdint>
#include <string>
#include <vector>

// What CVehicleModelInfo::SetClump (0x4C95C0) does with the frames of a
// vehicle clump, the only code that reads vehicle frame names: its render
// callbacks test the name of every atomic's frame, CClumpModelInfo::
// SetFrameIds (0x4C5460) gives each part of the class table its ID on the
// first frame of the part's name, and PreprocessHierarchy (0x4C8E60) finds the
// dummies, extras and upgrade mounts by name the same way, reads and destroys
// the dummies, takes the extras out of the hierarchy and collapses the
// damageable parts and the main wheel. A name search walks the hierarchy depth
// first from the root, each frame's children in reverse creation order
// (RwFrameAddChild puts a new child first), compares names without regard to
// case and passes over frames that already have an ID.
namespace verify {

struct VehicleSetup {
    // Per frame, what pairs it with a frame of the other clump: "part",
    // "dummy" or "mount" and the table name for a frame a table search
    // found, "extra" and the slot for an extra, else the name the loader's
    // frame rules give it (no "~", "_dam" or "_ok" and "_vlo" at the end) and,
    // from the second frame of that name in search order on, "#" and its
    // rank; "(root)" for the clump root.
    std::vector<std::string> keys;
    // Per frame: a table search found it, so the engine read its name.
    std::vector<bool> found;
    // Per frame: destroyed (dummies, the members of collapsed parts) or out
    // of the hierarchy (extras, and the frames below either).
    std::vector<bool> destroyed;
    std::vector<bool> detached;
    // Per atomic: the frame it ends on (collapsing moves it to the part).
    std::vector<int> atomicFrames;
};

VehicleSetup SetUpVehicle(const EngineClump& clump, vehicle::VehicleClass vehicleClass);

// The tests the class's render callbacks and HideDamagedAtomicCB (0x4C7720)
// make on the name of an atomic's frame, one bit each: "_vlo", "_dam" and
// "_ok" inside it, the "windscreen" prefix where the class's callback tests
// it, the rotor prefixes on helicopters and the exact names "moving_rotor",
// "moving_rotor2" and "boat_hi".
uint32_t RenderNameTests(const std::string& name, vehicle::VehicleClass vehicleClass);

}
