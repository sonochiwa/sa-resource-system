#pragma once

#include "converter/convert/anim_sources.h"
#include "converter/convert/asset_options.h"
#include "converter/verify/anim_rebuild.h"

#include <filesystem>

namespace verify {

// Rebuild results summed by kind of library.
struct AnimationTotals {
    RebuildTally cutscene;
    RebuildTally other;
};

// Reads a converted animation library back and checks it against the IFP:
// the asset data; one animation per clip; per sequence one node that binds it
// with a LINEAR rotation channel and a translation channel exactly when the
// sequence has translations, holding every key of the IFP; inputs that
// increase strictly and rotations of the length glTF allows. Then compares
// the package the loader builds from it with the IFP (CheckRebuild). Prints
// the results and returns false on any difference. glbOverride, when not
// empty, is checked instead of the converted glb.
bool VerifyAnimationLibrary(convert::AnimationFiles& files,
                            const convert::AnimationSource& source,
                            const std::filesystem::path& outDir,
                            const std::filesystem::path& glbOverride, AnimationTotals& totals);

// Prints the rebuild totals of cutscene and other libraries.
void PrintAnimationTotals(const AnimationTotals& totals);

// Verifies the animation libraries the options select. Returns the number of failures.
int VerifyAnimationAssets(const convert::AssetOptions& options);

}
