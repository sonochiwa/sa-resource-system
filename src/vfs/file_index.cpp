#include "vfs/file_index.h"

#include "core/module.h"
#include "vfs/logical_path.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <thread>
#include <unordered_map>

namespace vfs {
namespace {

constexpr wchar_t kManifestName[] = L"asset.json";

struct DirectoryListing {
    std::vector<FileEntry> files;
    std::vector<std::wstring> directories;
    bool hasManifest = false;
};

uint64_t Combine(DWORD high, DWORD low) {
    return (static_cast<uint64_t>(high) << 32) | low;
}

DirectoryListing List(const std::wstring& directory) {
    DirectoryListing listing;
    WIN32_FIND_DATAW data = {};
    const std::wstring query = directory + L"\\*";
    HANDLE find = FindFirstFileExW(query.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch,
                                   nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE) {
        return listing;
    }
    do {
        const std::wstring name = data.cFileName;
        if (name == L"." || name == L"..") {
            continue;
        }
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            listing.directories.push_back(name);
            continue;
        }
        FileEntry entry;
        entry.path = core::Narrow(name);
        entry.physical = directory + L"\\" + name;
        entry.size = Combine(data.nFileSizeHigh, data.nFileSizeLow);
        entry.writeTime =
            Combine(data.ftLastWriteTime.dwHighDateTime, data.ftLastWriteTime.dwLowDateTime);
        listing.hasManifest = listing.hasManifest || _wcsicmp(name.c_str(), kManifestName) == 0;
        listing.files.push_back(std::move(entry));
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return listing;
}

}  // namespace

struct DirectoryListings {
    std::unordered_map<std::wstring, DirectoryListing> byDirectory;
};

namespace {

// Directory listings dominate the scan (one per asset directory, thousands
// of them), so they are read ahead level by level on several threads; the
// walk then visits them in its own order, as a sequential walk would.
void ListTree(const std::vector<std::wstring>& roots, DirectoryListings& listings) {
    constexpr unsigned kMaxThreads = 8;
    const unsigned threads = std::clamp(std::thread::hardware_concurrency(), 1u, kMaxThreads);
    std::vector<std::wstring> level = roots;
    while (!level.empty()) {
        std::vector<DirectoryListing> results(level.size());
        std::atomic<size_t> next = 0;
        const auto work = [&level, &results, &next] {
            for (size_t i = next++; i < level.size(); i = next++) {
                results[i] = List(level[i]);
            }
        };
        std::vector<std::thread> pool;
        for (unsigned i = 1; i < threads && i < level.size(); ++i) {
            pool.emplace_back(work);
        }
        work();
        for (std::thread& thread : pool) {
            thread.join();
        }
        std::vector<std::wstring> children;
        for (size_t i = 0; i < level.size(); ++i) {
            for (const std::wstring& name : results[i].directories) {
                children.push_back(level[i] + L"\\" + name);
            }
            listings.byDirectory.emplace(std::move(level[i]), std::move(results[i]));
        }
        level = std::move(children);
    }
}

DirectoryListing Listing(const DirectoryListings& listings, const std::wstring& directory) {
    const auto found = listings.byDirectory.find(directory);
    return found != listings.byDirectory.end() ? found->second : List(directory);
}

std::string Join(const std::string& prefix, const std::string& name) {
    return prefix.empty() ? name : prefix + "/" + name;
}

void CollectFiles(const DirectoryListings& listings, uint32_t layer,
                  const std::wstring& directory, const std::string& prefix,
                  std::vector<FileEntry>& files) {
    DirectoryListing listing = Listing(listings, directory);
    for (FileEntry& file : listing.files) {
        file.path = Join(prefix, file.path);
        file.layer = layer;
        files.push_back(std::move(file));
    }
    for (const std::wstring& name : listing.directories) {
        CollectFiles(listings, layer, directory + L"\\" + name, Join(prefix, core::Narrow(name)),
                     files);
    }
}

}  // namespace

void FileIndex::Build(const std::vector<Layer>& layers, std::vector<std::string>& notes) {
    layers_ = layers;
    assets_.clear();
    directoryByKey_.clear();
    glbByKey_.clear();
    loose_.clear();
    std::vector<std::wstring> roots;
    for (const Layer& layer : layers_) {
        roots.push_back(layer.root);
    }
    DirectoryListings listings;
    ListTree(roots, listings);
    for (uint32_t i = 0; i < layers_.size(); ++i) {
        WalkLayer(listings, i, layers_[i].root, std::string(), notes);
    }
    HideFilesInsideAssets(notes);
}

void FileIndex::WalkLayer(const DirectoryListings& listings, uint32_t layer,
                          const std::wstring& directory, const std::string& prefix,
                          std::vector<std::string>& notes) {
    DirectoryListing listing = Listing(listings, directory);
    if (listing.hasManifest && !prefix.empty()) {
        AddDirectorySource(listings, layer, directory, prefix, notes);
        return;
    }
    for (FileEntry& file : listing.files) {
        file.path = Join(prefix, file.path);
        file.layer = layer;
        if (!IsValidLogicalPath(file.path)) {
            notes.push_back("warning: " + layers_[layer].name + ": " + file.path +
                            " is not a valid logical path; ignored");
            continue;
        }
        const AssetCategory category = AssetCategoryOf(file.path);
        if (category != AssetCategory::kNone) {
            AddGlbSource(layer, directory, std::move(file), category, notes);
            continue;
        }
        const std::string key = PathKey(file.path);
        auto existing = loose_.find(key);
        if (existing != loose_.end()) {
            notes.push_back(file.path + ": " + layers_[layer].name + " overrides " +
                            layers_[existing->second.layer].name);
            existing->second = std::move(file);
        } else {
            loose_.emplace(key, std::move(file));
        }
    }
    for (const std::wstring& name : listing.directories) {
        WalkLayer(listings, layer, directory + L"\\" + name, Join(prefix, core::Narrow(name)),
                  notes);
    }
}

void FileIndex::AddDirectorySource(const DirectoryListings& listings, uint32_t layer,
                                   const std::wstring& directory, const std::string& path,
                                   std::vector<std::string>& notes) {
    if (!IsValidLogicalPath(path)) {
        notes.push_back("warning: " + layers_[layer].name + ": " + path +
                        " is not a valid logical path; asset ignored");
        return;
    }
    AssetSource source;
    source.layer = layer;
    source.directory = directory;
    CollectFiles(listings, layer, directory, path, source.files);
    AddSource(path, AssetCategory::kNone, std::move(source), notes);
}

void FileIndex::AddGlbSource(uint32_t layer, const std::wstring& directory, FileEntry glb,
                             AssetCategory category, std::vector<std::string>& notes) {
    const std::string path = AssetPathOf(glb.path);
    if (!IsValidLogicalPath(path)) {
        notes.push_back("warning: " + layers_[layer].name + ": " + glb.path +
                        " does not name a valid asset path; ignored");
        return;
    }
    AssetSource source;
    source.layer = layer;
    source.directory = directory;
    source.files.push_back(std::move(glb));
    AddSource(path, category, std::move(source), notes);
}

void FileIndex::AddSource(const std::string& path, AssetCategory category, AssetSource source,
                          std::vector<std::string>& notes) {
    std::map<std::string, size_t>& byKey =
        category == AssetCategory::kNone ? directoryByKey_ : glbByKey_;
    const std::string key = PathKey(path);
    auto found = byKey.find(key);
    if (found == byKey.end()) {
        byKey.emplace(key, assets_.size());
        AssetEntry entry;
        entry.path = path;
        entry.category = category;
        entry.sources.push_back(std::move(source));
        assets_.push_back(std::move(entry));
        return;
    }
    AssetEntry& entry = assets_[found->second];
    notes.push_back(path + ": " + layers_[source.layer].name + " replaces the asset from " +
                    layers_[entry.sources.front().layer].name);
    entry.sources.insert(entry.sources.begin(), std::move(source));
}

// No partial merge: a loose file at a path inside any layer's asset directory
// is not visible (format.md 2.2).
void FileIndex::HideFilesInsideAssets(std::vector<std::string>& notes) {
    for (auto it = loose_.begin(); it != loose_.end();) {
        if (AssetContaining(it->first)) {
            notes.push_back("warning: " + layers_[it->second.layer].name + ": " +
                            it->second.path + " lies inside an asset directory of another "
                            "layer; ignored");
            it = loose_.erase(it);
        } else {
            ++it;
        }
    }
}

const AssetEntry* FileIndex::AssetContaining(std::string_view path) const {
    std::string key = PathKey(path);
    while (!key.empty()) {
        const size_t slash = key.find_last_of('/');
        if (slash == std::string::npos) {
            return nullptr;
        }
        key.resize(slash);
        auto found = directoryByKey_.find(key);
        if (found != directoryByKey_.end()) {
            return &assets_[found->second];
        }
    }
    return nullptr;
}

const FileEntry* FileIndex::Find(std::string_view path) const {
    const std::string key = PathKey(path);
    if (const AssetEntry* asset = AssetContaining(key)) {
        for (const FileEntry& file : asset->Selected().files) {
            if (PathKey(file.path) == key) {
                return &file;
            }
        }
        return nullptr;
    }
    auto found = loose_.find(key);
    return found != loose_.end() ? &found->second : nullptr;
}

std::vector<const FileEntry*> FileIndex::LooseFilesUnder(std::string_view prefix) const {
    std::vector<const FileEntry*> files;
    const std::string start = PathKey(prefix) + "/";
    for (auto it = loose_.lower_bound(start);
         it != loose_.end() && it->first.compare(0, start.size(), start) == 0; ++it) {
        files.push_back(&it->second);
    }
    return files;
}

bool FileIndex::LogicalPathOf(const std::wstring& physical, std::string& path) const {
    for (const Layer& layer : layers_) {
        const std::wstring& root = layer.root;
        if (physical.size() > root.size() + 1 &&
            _wcsnicmp(physical.c_str(), root.c_str(), root.size()) == 0 &&
            (physical[root.size()] == L'\\' || physical[root.size()] == L'/')) {
            path = PathKey(core::Narrow(physical.substr(root.size() + 1)));
            return true;
        }
    }
    return false;
}

}  // namespace vfs
