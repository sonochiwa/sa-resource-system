#pragma once

#include "core/json.h"
#include "registry/asset.h"
#include "vfs/file_index.h"
#include "vfs/index_cache.h"

#include <cstdint>
#include <string>
#include <vector>

// Reads one layer's copy of an asset: the data of an asset glb's root node
// or the asset.json of a texture folder (through the index cache), and the
// checks that decide whether this copy is usable or the next lower layer's
// copy is tried (format.md 2.2, 4).
namespace registry {

struct AssetRead {
    Asset asset;
    // The root node's extras.gtasa, or a texture folder's asset.json.
    core::JsonValue data;
    // legacyId, or empty.
    std::vector<int32_t> legacyIds;
};

// Parses and checks a source; on failure `error` says why.
bool ReadAssetSource(const vfs::AssetEntry& entry, size_t sourceIndex,
                     const std::vector<vfs::Layer>& layers, vfs::IndexCache& cache,
                     AssetRead& read, std::string& error);

// Reads the facts of every source's glb and the asset.json of every texture
// folder that the index cache lacks, on several threads, into the cache, so
// a start without a usable cache does not open thousands of files one after
// another.
void PrefetchAssetData(const vfs::FileIndex& index, vfs::IndexCache& cache);

// The data of the asset's current glb, read again from the file (the
// registry keeps only what it needs of it).
bool ReadAssetData(const Asset& asset, core::JsonValue& data, std::string& error);

}  // namespace registry
