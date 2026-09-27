#pragma once

#include "converter/convert/asset_options.h"
#include "converter/convert/ui_sources.h"

#include <string>
#include <vector>

namespace convert {

// The texture sets the options select: every source without --asset or with
// --asset texturesets, else the texturesets/<name> ones.
bool SelectTextureSets(const std::vector<TextureSetSource>& sources, const AssetOptions& options,
                       std::vector<const TextureSetSource*>& selected, std::string& error);

// Converts the selected model-less texture dictionaries into PNG folders,
// verifying each with --verify, and prints a line per folder. Returns the
// number of failures.
int ConvertTextureSetAssets(const AssetOptions& options);

}
