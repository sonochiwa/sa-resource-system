#pragma once

#include "registry/content_scan.h"

#include <cstdint>
#include <string>

// What a cooked file of an asset depends on, taken from the file index the
// scan built, so no file is touched to decide whether a cooked file is
// current.
namespace cook {

// The store name of something built from an asset: its key and a suffix
// such as "txd", "dff" or "pj1".
std::string AssetCookName(const registry::Asset& asset, const char* suffix);

// The stamp of a cooked file of an asset: the plugin build, the suffix and
// every file of the asset's selected directory (path, size, write time).
// withTextures adds the loose files under textures/ that uri images of a
// glb may name.
uint64_t AssetStamp(const registry::Content& content, const registry::Asset& asset,
                    const char* suffix, bool withTextures);

}  // namespace cook
