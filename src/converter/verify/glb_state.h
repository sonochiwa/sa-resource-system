#pragma once

#include "converter/gltf/glb_reader.h"
#include "converter/verify/model_state.h"
#include "vehicle/vehicle_classes.h"

#include <filesystem>
#include <string>
#include <vector>

namespace verify {

// Reads a vehicle glb the way the loader does (format.md 5 to 7, 13): finds the
// root by role, regenerates frame names from roles, maps paint and light keys
// back to the magic colours, and resolves texture names from image names and
// URIs, with rasters as the loader builds them from the content. Problems are
// loader-level errors found on the way.
bool BuildGlbState(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                   vehicle::VehicleClass vehicleClass, const std::string& modelName,
                   ModelState& state, std::vector<std::string>& problems, std::string& error);

}
