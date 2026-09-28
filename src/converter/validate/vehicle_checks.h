#pragma once

#include "converter/validate/glb_check.h"
#include "vehicle/vehicle_classes.h"
#include "vehicle/vehicle_tree.h"

#include <string>

namespace validate {

// The vehicle rules of format.md 5 and 12: every role against the class
// table of asset.json vehicleType, the parts the class needs, extras,
// paintjobs and collision, then the loader's own tree, frame plan, atomics
// and collision build, so validate rejects what the loader rejects.
void CheckVehicle(const GlbCheck& glb);

// The loader's steps after the tree (vehicle_pipeline.cpp): frame plan,
// frame names, atomics as the loader merges and welds them, collision file.
void CheckVehiclePlan(const GlbCheck& glb, vehicle::VehicleClass vehicleClass,
                      const vehicle::VehicleTree& tree);

// The role combinations the class table offers for a role, for fix hints:
// "side rf, side rr, side lf, side lr".
std::string OfferedCombinations(vehicle::VehicleClass vehicleClass, const std::string& role);

}  // namespace validate
