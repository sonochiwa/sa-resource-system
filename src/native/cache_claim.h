#pragma once

#include <cstdint>
#include <string>

// <game>\cache belongs to one build of the plugin: cache\build.txt names the
// build's identity (image_identity.h) and the cache format version it was
// written with. A cache without that file or with another is stale as a
// whole (native files, texture cache, index, zip extractions, level files,
// failed marks): its entries move into a stale folder, cache\stale-<time>,
// by rename, which costs start-up no time, and stale folders are deleted
// later. The file is written only after every entry has moved, so a swap
// that a crash cuts short leaves a cache without it, which the next start
// moves aside again.
namespace native {

// Makes the cache directory the cache of the build, creating it when
// missing. False when an entry cannot be moved; the cache then stays stale
// and the next start tries again.
bool ClaimCache(const std::wstring& cacheDirectory, uint64_t identity, uint64_t formatVersion);

// Deletes the stale folders of the cache directory. A link inside them is
// removed, never followed, so nothing outside the cache directory is
// deleted.
void DeleteStaleCaches(const std::wstring& cacheDirectory);

}  // namespace native
