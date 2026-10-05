#pragma once

#include "native/store_files.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// <game>\cache\native: the native files, one per resource name (an asset key
// and what was built from it, e.g. vehicles/infernus.txd), each named with
// the stamp of its inputs. A file whose inputs changed is simply not found
// and is built again, and the new file replaces the old one. The cache holds
// the files of one plugin build only (cache_claim.h).
namespace native {

// FNV-1a over everything a native file depends on, seeded with the plugin
// build (the digest of its code and data, native/image_identity.h) and the
// cache format version.
class Stamp {
public:
    explicit Stamp(std::string_view purpose);
    Stamp& Add(std::string_view text);
    Stamp& Add(uint64_t value);
    uint64_t Value() const { return value_; }

private:
    uint64_t value_;
};

// Claims the cache for the running build (cache_claim.h), deletes stale
// caches on a thread of its own and lists the store. Runs once on the
// initialization thread, before anything else uses the cache. Without the
// plugin build's identity the cache is left alone and the store stays
// closed: nothing is found or written.
void OpenStore(const std::wstring& cacheDirectory);

// The native file of a name and stamp, when it exists.
bool Find(const std::string& name, uint64_t stamp, StoredFile& file);

// Reads a whole native file, for loaders outside the streaming code.
bool Load(const std::string& name, uint64_t stamp, std::vector<uint8_t>& bytes);

// Writes the native file on the store's own thread. With a streaming ID the
// resource reads the new file from the next time it streams in.
void Save(const std::string& name, uint64_t stamp, std::vector<uint8_t> bytes,
          int32_t streamingId = -1);

// Writes the native file on the calling thread, for a caller that binds it
// right away; false when it cannot be written.
bool SaveNow(const std::string& name, uint64_t stamp, const std::vector<uint8_t>& bytes,
             StoredFile& file);

// A native file by name and stamp.
struct Target {
    std::string name;
    uint64_t stamp = 0;
};

// The native file a streamed resource should read, set when it is bound:
// its loader writes it after building the resource from content. The first
// target set for a resource stays. A resource outside the streaming table
// (a model loaded by name, whose slot changes with every request) takes a
// negative ID below -1: it is built in the background like the others, and
// its file is only bound at the next start.
void SetTarget(int32_t streamingId, const std::string& name, uint64_t stamp);

// The same for a resource with copies in several layers: the targets of the
// copy it builds from first, then of the copies it falls back to. The
// resources of one model (its model, dictionary and paintjobs) name it as
// their owner, since they all move to the model's next copy together.
void SetTargets(int32_t streamingId, std::vector<Target> copies, int32_t owner = -1);

// The copy a resource builds from failed: it is marked (MarkFailed), and the
// resource, or every resource of its owner, writes to the next copy's target
// from now on; one without a next copy no longer writes one.
void FailTarget(int32_t streamingId);

// Keeps a copy that failed to build from being chosen again while its files
// and the plugin build stay the same. A failed copy never gets a native file.
void MarkFailed(const Target& target);

// True when a copy was marked failed with this stamp.
bool Failed(const Target& target);

// Saves the native file of a resource that has a target; false without one.
// With expected, only while the resource still writes to that target: a build
// made off the main thread may predate a fallback to another copy.
bool SaveTarget(int32_t streamingId, std::vector<uint8_t> bytes,
                const Target* expected = nullptr);

// The resources with a target whose native file does not exist yet, and the
// target each writes to.
std::vector<std::pair<int32_t, Target>> TargetsWithoutFile();

// Main thread: rebinds the resources whose native files have been written
// since the last call, when they are not being read.
void ApplySaved();

}  // namespace native
