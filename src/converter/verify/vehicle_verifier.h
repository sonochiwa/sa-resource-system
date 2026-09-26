#pragma once

#include "converter/convert/asset_options.h"
#include "converter/convert/game_files.h"
#include "converter/convert/texture_library.h"
#include "converter/librw_session.h"

#include <filesystem>
#include <string>

namespace verify {

// Reads a converted vehicle's glb back and compares it with the vanilla DFF,
// TXD and COL data; prints the comparison. glbOverride replaces the glb of
// the output tree (for a file saved by another tool next to it). True when
// the glb loads and nothing differs.
bool VerifyVehicle(convert::GameFiles& files, LibrwSession& session,
                   const convert::TextureDictionary& shared, const std::string& model,
                   const std::filesystem::path& outDir, const std::filesystem::path& glbOverride);

// Verifies the vehicles the options select. Returns the number of failures.
int VerifyVehicleAssets(const convert::AssetOptions& options);

}
