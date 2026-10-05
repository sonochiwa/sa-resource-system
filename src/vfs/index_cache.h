#pragma once

#include <cstdint>
#include <map>
#include <string>

// cache\index.bin: what the scan read from each file (the asset.json text of
// a texture folder, the facts taken from the JSON chunk of a glb, its root
// data included), keyed by physical path and valid while the file keeps its
// size and write time. Deleting the file only makes the next start read
// every file again.
namespace vfs {

enum class CacheKind : uint32_t {
    kManifest = 1,
    kGlbFacts = 2,
};

class IndexCache {
public:
    // Loads the cache; a missing or foreign file leaves it empty.
    void Load(const std::wstring& path);
    // Writes the records used since Load when anything changed.
    bool Save(const std::wstring& path);

    // The payload stored for the file, or nullptr when the file changed.
    const std::string* Find(const std::wstring& physical, uint64_t size, uint64_t writeTime,
                            CacheKind kind);
    // The same check without counting it as a hit or a miss.
    bool Contains(const std::wstring& physical, uint64_t size, uint64_t writeTime,
                  CacheKind kind) const;
    void Store(const std::wstring& physical, uint64_t size, uint64_t writeTime, CacheKind kind,
               std::string payload);

    size_t Hits() const { return hits_; }
    size_t Misses() const { return misses_; }

private:
    struct Record {
        uint64_t size = 0;
        uint64_t writeTime = 0;
        std::string payload;
        bool used = false;
    };

    std::map<std::pair<std::wstring, uint32_t>, Record> records_;
    bool dirty_ = false;
    size_t hits_ = 0;
    size_t misses_ = 0;
};

}  // namespace vfs
