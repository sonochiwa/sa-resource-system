#pragma once

#include "converter/convert/asset_options.h"
#include "converter/convert/cutscene_data.h"
#include "converter/convert/cutscene_models.h"

#include <string>
#include <vector>

namespace convert {

// The named clumps and cutscenes the options select: all of them without
// --asset or with --asset cutscenes, else those named by cutscenes/<name>
// (a model or a cutscene name).
bool SelectCutsceneSources(const AssetOptions& options, std::vector<NamedClumpSource>& clumps,
                           std::vector<CutsceneSource>& cutscenes,
                           std::vector<std::string>& skipped, std::string& error);

// Converts the selected named clumps and cutscene data files, verifying
// each with --verify, and prints a line per asset. Returns the number of
// failures.
int ConvertCutsceneAssets(const AssetOptions& options);

}
