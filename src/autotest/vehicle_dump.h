#pragma once

#include <cstdint>
#include <vector>

namespace autotest {

// Writes the loaded model of a vehicle to the log between "dump begin" and
// "dump end" lines: the frame tree with its atomics, the vehicle structure
// (doors, dummies, upgrade mounts, extras, damageable mask), the colour
// combinations, the 2dfx the engine sees, the collision model, the model's
// texture dictionary and the loaded paintjob dictionaries. `source` says
// whether the loader built the model.
void DumpVehicleModel(int32_t modelId, const char* source);

// TXD slots of the model's paintjobs, in m_anRemapTxds order.
std::vector<int32_t> RemapTxdSlots(int32_t modelId);

}  // namespace autotest
