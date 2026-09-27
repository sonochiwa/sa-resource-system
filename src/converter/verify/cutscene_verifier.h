#pragma once

#include "converter/convert/asset_options.h"
#include "converter/convert/cutscene_data.h"
#include "converter/convert/cutscene_models.h"
#include "converter/convert/game_files.h"
#include "converter/librw_session.h"

#include <filesystem>

namespace verify {

// Reads a converted named clump's glb back and compares it with the vanilla
// DFF and TXD: frames with their names, parents and rest transforms, the
// atomics' geometry and materials, every texture, the HAnim nodes in order
// with their frames and bone IDs, the inverse bind matrices, and asset.json.
// glbOverride replaces the converted glb. Prints the comparison; true when
// nothing unexplained differs.
bool VerifyNamedClump(convert::GameFiles& archive, convert::GameFiles& parents,
                      LibrwSession& session, const convert::TextureDictionary& vehicleTextures,
                      const convert::NamedClumpSource& source,
                      const std::filesystem::path& outDir,
                      const std::filesystem::path& glbOverride);

// Compares a cutscene's copied .cut and .dat files with anim\cuts.img.
bool VerifyCutsceneData(convert::GameFiles& archive, const convert::CutsceneSource& cutscene,
                        const std::filesystem::path& outDir);

// Verifies the named clumps and cutscenes the options select. Returns the
// number of failures.
int VerifyCutsceneAssets(const convert::AssetOptions& options);

}
