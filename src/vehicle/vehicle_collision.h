#pragma once

#include "model/gltf_document.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vehicle {

// The COL3 chunk of a vehicle's collision (format.md 11), compiled with the
// vehicle rules. False when the model has no collision or the chunk would
// not fit the engine's scratch buffer.
bool BuildCollisionFile(const model::GltfDocument& document, std::vector<uint8_t>& file,
                        std::string& error);

}  // namespace vehicle
