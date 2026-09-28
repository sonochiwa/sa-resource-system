#pragma once

#include "converter/convert/asset_options.h"
#include "converter/convert/cutscene_data.h"
#include "converter/convert/cutscene_models.h"
#include "converter/convert/game_files.h"
#include "converter/convert/dff_model.h"
#include "converter/librw_session.h"
#include "converter/verify/state_compare.h"

#include <filesystem>
#include <string>
#include <vector>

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

// Compares a clump glb with the clump the vanilla DFF builds (frames,
// atomics, textures, HAnim nodes and bone IDs, skin), as for a named clump;
// textures are the model's own dictionary chain, vehicleTextures those of
// vehicle.txd. False with error when either side cannot be read.
bool CompareClumpGlb(const convert::SourceModel& model, const convert::TextureDictionary& textures,
                     const convert::TextureDictionary& vehicleTextures,
                     const std::filesystem::path& glbPath,
                     const std::filesystem::path& textureCache, CompareReport& report,
                     std::vector<std::string>& problems, std::string& error);

// Compares a cutscene's copied .cut and .dat files with anim\cuts.img.
bool VerifyCutsceneData(convert::GameFiles& archive, const convert::CutsceneSource& cutscene,
                        const std::filesystem::path& outDir);

// Verifies the named clumps and cutscenes the options select. Returns the
// number of failures.
int VerifyCutsceneAssets(const convert::AssetOptions& options);

}
