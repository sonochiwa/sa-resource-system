#pragma once

#include "vehicle/vehicle_tree.h"

#include <cstdint>
#include <vector>

namespace vehicle {

// The 2dfx plugin stream (geometry plugin 0x253F2F8) of the vehicle's corona
// lights (format.md 10): positions in vehicle space, colours back to sRGB
// bytes. Empty when the vehicle has none.
std::vector<uint8_t> BuildEffectStream(const VehicleTree& tree);

}  // namespace vehicle
