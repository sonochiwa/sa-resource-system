#pragma once

#include "converter/convert/asset_options.h"
#include "converter/convert/game_files.h"
#include "converter/convert/ui_sources.h"
#include "converter/librw_session.h"

#include <filesystem>

namespace verify {

// Reads a converted texture set back (PNG files, the textureSet manifest and
// the texture cache) and compares the dictionary the loader builds from it
// with the vanilla TXD, texture by texture: names, size, alpha, texels,
// raster format and levels, filter and addressing. Differences the format
// cannot avoid (a raster format other than DXT, 8888 or 888 stored 32-bit, mip
// levels rebuilt from the PNG, addressing modes RW has but textureSettings
// lacks) are explained; everything else is a difference. Prints a summary and
// returns false when a difference remains.
bool VerifyTextureSet(convert::GameFiles& files, LibrwSession& session,
                      const convert::TextureSetSource& source,
                      const std::filesystem::path& outDir);

// Verifies the texture sets the options select. Returns the number of failures.
int VerifyTextureSetAssets(const convert::AssetOptions& options);

}
