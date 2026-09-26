#pragma once

#include "converter/convert/vehicle_roles.h"
#include "converter/gltf/glb_reader.h"
#include "converter/verify/model_state.h"

#include <filesystem>
#include <string>
#include <vector>

namespace verify {

// Reads a vehicle glb the way the loader does (spec sections 3-8): finds the
// root by role, regenerates frame names from roles, maps paint and light keys
// back to the magic colours, and resolves texture names from image names and
// URIs, with rasters from the texture cache. Problems are loader-level errors
// found on the way.
bool BuildGlbState(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                   const std::filesystem::path& textureCache,
                   convert::VehicleClass vehicleClass, const std::string& modelName,
                   ModelState& state, std::vector<std::string>& problems, std::string& error);

}
