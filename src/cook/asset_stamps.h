#pragma once

#include "cook/cook_store.h"
#include "registry/content_scan.h"

#include <cstdint>
#include <string>
#include <vector>

// What a cooked file of an asset depends on, taken from the file index the
// scan built, so no file is touched to decide whether a cooked file is
// current. Each layer's copy of an asset cooks to a name of its own.
namespace cook {

// The store name of something built from the asset's current copy: its key,
// the copy's layer and a suffix such as "txd", "dff" or "pj1".
std::string AssetCookName(const registry::Asset& asset, const char* suffix);

// The stamp of a cooked file of the asset's current copy: the plugin build,
// the suffix and every file of that copy's directory (path, size, write
// time). withTextures adds the loose files under textures/ that uri images
// of a glb may name.
uint64_t AssetStamp(const registry::Content& content, const registry::Asset& asset,
                    const char* suffix, bool withTextures);

// The targets of the current copy, then of each lower layer's copy in the
// order the loaders fall back to them (format.md 2.3).
std::vector<Target> AssetTargets(const registry::Content& content, const registry::Asset& asset,
                                 const char* suffix, bool withTextures);

}  // namespace cook
