#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/material_builder.h"
#include "converter/gltf/gltf_document.h"
#include "vehicle/vehicle_classes.h"

#include <string>
#include <vector>

namespace convert {

// Builds the glTF scene of a vehicle DFF: one node per frame with its role
// in extras.gtasa, a mesh per atomic, collision and every 2dfx entry the
// engine reads below the model root. Notes list every change to the vanilla
// structure.
bool BuildVehicleScene(const SourceModel& model, vehicle::VehicleClass vehicleClass,
                       const std::string& modelName, MaterialBuilder& materials,
                       gltf::Document& document, std::vector<std::string>& notes,
                       std::string& error);

}
