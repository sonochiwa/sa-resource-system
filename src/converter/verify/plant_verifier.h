#pragma once

#include "converter/convert/asset_options.h"

namespace verify {

// Grass atomic geometry, native loader layout, material/texture and effect
// data against the player's original models/grass DFFs and plant1.txd.
// Prints per-model results and returns the number of failures.
int VerifyPlantAssets(const convert::AssetOptions& options);

}
