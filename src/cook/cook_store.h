#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// <game>\cache\cooked: the cooked files, one per resource name (an asset key
// and what was built from it, e.g. vehicles/infernus.txd), each named with
// the stamp of its inputs. A file whose inputs or plugin build changed is
// simply not found and is cooked again; the store keeps one older stamp per
// name, so switching between two builds does not cook everything twice.
namespace cook {

// FNV-1a over everything a cooked file depends on, seeded with the plugin
// build (its link time stamp) and the cooked format version.
class Stamp {
public:
    explicit Stamp(std::string_view purpose);
    Stamp& Add(std::string_view text);
    Stamp& Add(uint64_t value);
    uint64_t Value() const { return value_; }

private:
    uint64_t value_;
};

// Lists the store. Runs once on the initialization thread, before the game
// binds its streamed resources.
void OpenStore(const std::wstring& cacheDirectory);

struct CookedFile {
    std::wstring path;
    uint64_t size = 0;
};

// The cooked file of a name and stamp, when it exists.
bool Find(const std::string& name, uint64_t stamp, CookedFile& file);

// Reads a whole cooked file, for loaders outside the streaming code.
bool Load(const std::string& name, uint64_t stamp, std::vector<uint8_t>& bytes);

// Writes the cooked file on the store's own thread. With a streaming ID the
// resource reads the new file from the next time it streams in.
void Save(const std::string& name, uint64_t stamp, std::vector<uint8_t> bytes,
          int32_t streamingId = -1);

// The cooked file a streamed resource should read, set when it is bound:
// its loader cooks it after building the resource from content. The first
// target set for a resource stays.
void SetTarget(int32_t streamingId, const std::string& name, uint64_t stamp);

// Forgets the target of a resource that now builds from other content (a
// lower layer), so that build is not cooked under the target's stamp.
void DropTarget(int32_t streamingId);

// Saves the cooked file of a resource that has a target; false without one.
bool SaveTarget(int32_t streamingId, std::vector<uint8_t> bytes);

// The resources with a target whose cooked file does not exist yet.
std::vector<int32_t> TargetsWithoutFile();

// Main thread: rebinds the resources whose cooked files have been written
// since the last call, when they are not being read.
void ApplySaved();

}  // namespace cook
