#pragma once

#include "converter/convert/anim_sources.h"
#include "converter/convert/asset_options.h"

#include <string>
#include <vector>

namespace convert {

// The IFP files the options select: every file without --asset or with
// --asset anims, else the anims/<name> ones.
bool SelectAnimationSources(const AnimationFiles& files, const AssetOptions& options,
                            std::vector<const AnimationSource*>& selected, std::string& error);

// Converts the selected animation libraries, verifying each one with
// --verify, and prints a line per library. Returns the number of failures.
int ConvertAnimationAssets(const AssetOptions& options);

}
