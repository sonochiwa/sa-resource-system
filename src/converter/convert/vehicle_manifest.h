#pragma once

#include "converter/convert/handling_definition.h"
#include "converter/convert/texture_library.h"
#include "converter/convert/vehicle_definition.h"
#include "vehicle/vehicle_classes.h"

#include <string>
#include <vector>

namespace convert {

// Builds the vehicle's asset.json (asset.schema.json, type vehicle) from its
// IDE, handling, carcols and carmods lines. Fails on data the manifest
// cannot express and the engine reads, such as handling flag bits without a
// name; notes list data dropped because no reader exists. looseTextures get
// their settings in "textures".
bool BuildVehicleManifest(const VehicleDefinition& vehicle, const HandlingDefinition& handling,
                          vehicle::VehicleClass vehicleClass,
                          const std::vector<const TextureImage*>& looseTextures, std::string& json,
                          std::vector<std::string>& notes, std::string& error);

}
