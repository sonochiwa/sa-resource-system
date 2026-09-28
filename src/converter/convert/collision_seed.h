#pragma once

#include "converter/convert/asset_options.h"

namespace convert {

// Seeds the loader's collision cache (format.md 8) with the vanilla streamed
// COL archives: <outDir>/cache/collision/<archive> holds the archive's bytes
// and <archive>.key the stamps and SHA-256 of the archive and of the glb of
// every converted world object with an entry in it, so the loader streams
// the vanilla collision, face groups included, while those glbs are
// unchanged. Run after the objects are converted. Returns the number of
// failures.
int SeedCollisionAssets(const AssetOptions& options);

}
