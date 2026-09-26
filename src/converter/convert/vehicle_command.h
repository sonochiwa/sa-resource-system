#pragma once

#include "converter/convert/asset_options.h"
#include "converter/convert/game_files.h"

#include <string>
#include <vector>

namespace convert {

// The vehicles the options select: every vehicle of vehicles.ide without
// --asset or with --asset vehicles, else the vehicles/<name> ones.
bool SelectVehicles(const GameFiles& files, const AssetOptions& options,
                    std::vector<std::string>& models, std::string& error);

// Converts the selected vehicles and vehicle.txd, verifying each vehicle with
// --verify, and prints a line per vehicle. Returns the number of failures.
int ConvertVehicleAssets(const AssetOptions& options);

}
