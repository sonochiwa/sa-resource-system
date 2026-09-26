#pragma once

#include "model/gltf_document.h"
#include "vehicle/vehicle_tree.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vehicle {

// Builds the COL3 file of a vehicle's collision nodes (format.md 8): spheres
// and boxes from empty nodes, faces and shadow faces from collision meshes,
// with vertices welded and compressed as the engine stores them, and bounds
// from the root's collisionBounds or computed. False when the model has no
// collision or the file would not fit the engine's scratch buffer.
bool BuildCollisionFile(const VehicleTree& tree, const std::string& modelName,
                        std::vector<uint8_t>& file, std::string& error);

}  // namespace vehicle
