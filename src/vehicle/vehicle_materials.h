#pragma once

#include "model/extras.h"
#include "model/material_builder.h"

namespace vehicle {

// Expresses paint slots, lamp lenses and plates the way the stock vehicle
// code recognises them: magic colours, the shared vehiclelights128 texture
// and the carplate and carpback texture names. The unchanged SetClump and
// SetEditableMaterials paths then give them their stock behaviour.
void ApplyVehicleConventions(const model::MaterialExtras& extras, model::MaterialSpec& spec);

}  // namespace vehicle
