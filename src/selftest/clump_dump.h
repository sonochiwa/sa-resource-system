#pragma once

#include <cstdint>

namespace selftest {

// Writes the loaded model of a vehicle to the log between "dump begin" and
// "dump end" lines: the frame tree with names, component IDs and matrices,
// atomics with their flags, geometry counts and materials, the dummy and
// upgrade tables and the model's texture dictionary. Children and lists are
// sorted, so dumps of a DFF and of a glb build compare line by line.
void DumpVehicleModel(int32_t modelId);

}  // namespace selftest
