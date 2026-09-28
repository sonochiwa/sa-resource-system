#pragma once

#include "core/json.h"
#include "registry/asset.h"
#include "vfs/file_index.h"
#include "vfs/index_cache.h"

#include <cstdint>
#include <string>
#include <vector>

// Reads one layer's copy of an asset: the manifest (through the index
// cache) and the checks that decide whether this copy is usable or the next
// lower layer's copy is tried (format.md 2.3, 12.1).
namespace registry {

struct ManifestRead {
    Asset asset;
    core::JsonValue manifest;
    // legacyId as written: one value, an array for slot assets, or empty.
    std::vector<int32_t> legacyIds;
};

// Parses and checks a source; on failure `error` says why.
bool ReadAssetSource(const vfs::AssetEntry& entry, size_t sourceIndex,
                     const std::vector<vfs::Layer>& layers, vfs::IndexCache& cache,
                     ManifestRead& read, std::string& error);

// Reads every source's asset.json that the index cache lacks, on several
// threads, into the cache, so a start without a usable cache does not open
// thousands of small files one after another.
void PrefetchManifests(const vfs::FileIndex& index, vfs::IndexCache& cache);

}  // namespace registry
