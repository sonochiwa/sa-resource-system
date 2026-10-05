#pragma once

#include "converter/convert/asset_options.h"
#include "converter/convert/game_files.h"
#include "converter/convert/ped_catalog.h"
#include "converter/librw_session.h"

#include <filesystem>

namespace verify {

// Reads a converted ped's glb back and compares it with the vanilla DFF and
// TXD: frames and their bone IDs, parents and rest transforms, vertices with
// their skin weights (within 1e-4) and bone indices, triangles, materials,
// every texture, the inverse bind matrices, and the asset data against the
// peds.ide line. Weights that differ only by the normalisation the engine
// applies at load are explained. glbOverride replaces the converted glb.
// Prints the comparison; true when nothing unexplained differs.
bool VerifyPed(convert::GameFiles& files, LibrwSession& session, const convert::PedSource& source,
               const std::filesystem::path& outDir, const std::filesystem::path& glbOverride);

// Verifies the peds the options select. Returns the number of failures.
int VerifyPedAssets(const convert::AssetOptions& options);

}
