#pragma once

#include "converter/convert/object_catalog.h"

#include <string>

namespace convert {

// Resolves a non-default wheel ID through the final loaded model catalog.
// Only converted wheel upgrade parts are representable as wheels.model.
bool VehicleWheelAsset(const ModelDefinition* model, int id, std::string& path,
                       std::string& error);

}
