#pragma once

#include "converter/convert/asset_options.h"

namespace convert {

// Selects actual grass DFF names in deterministic order.
// Missing folders, empty selections and unknown explicit names are errors.
bool SelectPlantModels(const AssetOptions& options, std::vector<std::string>& stems,
                       std::string& error);

// Converts the grass models CPlantMgr reads by path from models\grass into
// content/plants/<name>.glb, one atomic model each (format.md 9.2),
// whose textures reference the plant1.txd folder textures/grass by uri.
// Prints a line per model and returns the number of failures.
int ConvertPlantAssets(const AssetOptions& options);

}
