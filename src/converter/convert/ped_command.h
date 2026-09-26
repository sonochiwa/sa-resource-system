#pragma once

#include "converter/convert/asset_options.h"
#include "converter/convert/game_files.h"
#include "converter/convert/ped_catalog.h"

#include <string>
#include <vector>

namespace convert {

// The peds the options select: every ped without --asset or with --asset
// peds, else the peds/<name> ones. skipped lists what the full list leaves
// out, with the reason.
bool SelectPedSources(GameFiles& files, const AssetOptions& options,
                      std::vector<PedSource>& selected, std::vector<std::string>& skipped,
                      std::string& error);

// Converts the selected peds, verifying each one with --verify, and prints
// a line per ped. Returns the number of failures.
int ConvertPedAssets(const AssetOptions& options);

}
