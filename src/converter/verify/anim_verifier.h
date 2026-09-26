#pragma once

#include "converter/convert/anim_sources.h"
#include "converter/convert/asset_options.h"

#include <filesystem>

namespace verify {

// Reads a converted animation library back and compares every clip, bone and
// key with the IFP as the engine plays it: key times exactly, rotations
// within 1e-4 after normalisation and sign alignment, translations and
// scales within 1e-4. Differences the conversion documents (dropped
// unplayable keys, shifted and raised times) and constant rest-pose channels
// an editor adds are counted as explained. Prints a summary line and returns
// false when an unexplained difference remains. glbOverride, when not
// empty, is checked instead of the converted glb.
bool VerifyAnimationLibrary(convert::AnimationFiles& files,
                            const convert::AnimationSource& source,
                            const std::filesystem::path& outDir,
                            const std::filesystem::path& glbOverride);

// Verifies the animation libraries the options select. Returns the number of failures.
int VerifyAnimationAssets(const convert::AssetOptions& options);

}
