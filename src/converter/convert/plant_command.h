#pragma once

#include "converter/convert/asset_options.h"

namespace convert {

// Converts the grass models CPlantMgr reads by path from models\grass into
// content/base/plants/<name>.glb, one atomic model each (format.md 9.2),
// whose textures reference the plant1.txd folder textures/grass by uri.
// Prints a line per model and returns the number of failures.
int ConvertPlantAssets(const AssetOptions& options);

}
