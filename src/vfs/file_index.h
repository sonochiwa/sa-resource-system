#pragma once

#include "vfs/asset_paths.h"
#include "vfs/layers.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// The resolved view of all layers: which physical file a logical path means.
namespace vfs {

// Every directory listing of the layers, read ahead on several threads.
struct DirectoryListings;

struct FileEntry {
    // Logical path in the case found on disk.
    std::string path;
    std::wstring physical;
    uint64_t size = 0;
    // FILETIME of the last write.
    uint64_t writeTime = 0;
    uint32_t layer = 0;
};

// One layer's copy of an asset: its glb, or for an asset directory (a
// texture folder holding asset.json, format.md 13.4) every file inside it,
// subdirectories included.
struct AssetSource {
    uint32_t layer = 0;
    // The asset directory, or the directory that holds the glb.
    std::wstring directory;
    std::vector<FileEntry> files;
};

// An asset and every layer that provides it, highest first. The registry
// selects the first source that passes validation (format.md 2.2).
struct AssetEntry {
    std::string path;
    // kNone for an asset directory.
    AssetCategory category = AssetCategory::kNone;
    std::vector<AssetSource> sources;
    size_t selected = 0;

    bool IsDirectory() const { return category == AssetCategory::kNone; }
    const AssetSource& Selected() const { return sources[selected]; }
};

class FileIndex {
public:
    // Walks every layer, lowest first. Notes report overrides and ignored
    // files.
    void Build(const std::vector<Layer>& layers, std::vector<std::string>& notes);

    const std::vector<Layer>& Layers() const { return layers_; }
    std::vector<AssetEntry>& Assets() { return assets_; }
    const std::vector<AssetEntry>& Assets() const { return assets_; }

    // The visible file of a logical path: inside an asset directory from the
    // selected source, elsewhere from the highest layer. nullptr when absent.
    const FileEntry* Find(std::string_view path) const;

    // Visible loose files (no asset glb and outside asset directories) whose
    // logical path starts with prefix + "/", in path order.
    std::vector<const FileEntry*> LooseFilesUnder(std::string_view prefix) const;

    // The asset directory that holds a logical path, or nullptr.
    const AssetEntry* AssetContaining(std::string_view path) const;

    // Maps a physical file below a layer root back to its logical path.
    bool LogicalPathOf(const std::wstring& physical, std::string& path) const;

private:
    void WalkLayer(const DirectoryListings& listings, uint32_t layer,
                   const std::wstring& directory, const std::string& prefix,
                   std::vector<std::string>& notes);
    void AddDirectorySource(const DirectoryListings& listings, uint32_t layer,
                            const std::wstring& directory, const std::string& path,
                            std::vector<std::string>& notes);
    void AddGlbSource(uint32_t layer, const std::wstring& directory, FileEntry glb,
                      AssetCategory category, std::vector<std::string>& notes);
    void AddSource(const std::string& path, AssetCategory category, AssetSource source,
                   std::vector<std::string>& notes);
    void HideFilesInsideAssets(std::vector<std::string>& notes);

    std::vector<Layer> layers_;
    std::vector<AssetEntry> assets_;
    // Asset directories and asset glbs by path key; the two may share a key.
    std::map<std::string, size_t> directoryByKey_;
    std::map<std::string, size_t> glbByKey_;
    std::map<std::string, FileEntry> loose_;
};

}  // namespace vfs
