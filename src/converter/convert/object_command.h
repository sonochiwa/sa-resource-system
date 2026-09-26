#pragma once

#include "converter/convert/asset_options.h"

namespace convert {

// Converts the world objects and weapons the options select (all of them
// without --asset), verifying each with --verify, writes the shared textures
// they use and prints a line per model. Returns the number of failures.
int ConvertObjectAssets(const AssetOptions& options);

// Verifies the selected converted objects and weapons against the DFF, COL,
// TXD and IDE data. Returns the number of models with differences.
int VerifyObjectAssets(const AssetOptions& options);

}
