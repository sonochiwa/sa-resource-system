#pragma once

#include "vehicle/vehicle_tree.h"

#include <cstdint>
#include <vector>

namespace vehicle {

// The 2dfx plugin stream (geometry plugin 0x253F2F8) of every corona and
// effect node of the vehicle, positions in vehicle space, laid out as for a
// world object (format.md 10). Empty when the vehicle has none.
//
// The game reads a vehicle's 2dfx through the paths every entity shares.
// CVehicle::PreRender (0x6D6480), which every vehicle class's PreRender
// calls, runs CEntity::ProcessLightsForEntity (0x6FC7A0) for lights and sun
// glare. CEntity::SetModelIndex (0x532AE0) creates the RwObject through
// CEntity::CreateRwObject (0x533D30, the slot of every vehicle class), whose
// CEntity::CreateEffects (0x533790) starts particles on the vehicle's frame
// and places entrances, road signs and escalators once in the world. The
// game takes attractors, interiors, trigger points and cover points from
// buildings and objects only, so on a vehicle those four are never used;
// validate reports them (format.md 7.1).
std::vector<uint8_t> BuildEffectStream(const VehicleTree& tree);

}  // namespace vehicle
