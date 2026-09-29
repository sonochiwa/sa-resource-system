#include "ui/texture_sets.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "game/addresses.h"
#include "vfs/layers.h"
#include "vfs/logical_path.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <memory>

namespace ui {
namespace {

// Longest wait of a dictionary load for the scan, which takes well under a
// second unless a zip mod is being extracted.
constexpr DWORD kScanTimeoutMilliseconds = 30000;
constexpr size_t kMaxTextureName = 31;
constexpr wchar_t kManifestName[] = L"asset.json";
constexpr char kImgSuffix[] = ".img/";
constexpr char kTxdSuffix[] = ".txd";

// Where texture sets live and how deep below that the scan looks: ui/hud,
// ui/radar/radar00 and ui/script/ld_beat, but only textures/<name>, so the
// thousands of shared model textures are never walked. vehicle.txd is the
// folder of its textures the vehicles share (depth 0: the folder itself).
struct Root {
    const char* path;
    int depth;
};
constexpr Root kRoots[] = {{"ui", 2}, {"textures/shared/vehicle", 0}, {"textures", 1}};

struct Candidate {
    uint32_t layer = 0;
    std::wstring directory;
    std::string path;
};

struct Index {
    std::vector<vfs::Layer> layers;
    std::vector<std::unique_ptr<TextureSet>> sets;
    std::map<std::string, const TextureSet*> byFile;
};

std::atomic<const Index*> g_index = nullptr;

HANDLE ReadyEvent() {
    static const HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return event;
}

std::wstring Widen(const std::string& text) {
    return std::wstring(text.begin(), text.end());
}

void Walk(uint32_t layer, const std::wstring& directory, const std::string& path, int depth,
          std::map<std::string, std::vector<Candidate>>& candidates) {
    for (const std::wstring& name : core::ListSubdirectories(directory)) {
        const std::wstring child = directory + L"\\" + name;
        const std::string childPath = path + "/" + core::Narrow(name);
        if (!vfs::IsValidLogicalPath(childPath)) {
            continue;
        }
        if (core::FileExists(child + L"\\" + kManifestName)) {
            candidates[vfs::PathKey(childPath)].push_back({layer, child, childPath});
        } else if (depth > 1) {
            Walk(layer, child, childPath, depth - 1, candidates);
        }
    }
}

// The slot name of a dictionary inside an IMG archive (the entry name
// without .txd), or empty.
std::string StreamedSlotName(const std::string& legacyKey) {
    const size_t img = legacyKey.find(kImgSuffix);
    const size_t suffix = sizeof(kTxdSuffix) - 1;
    if (img == std::string::npos || legacyKey.size() <= suffix ||
        legacyKey.compare(legacyKey.size() - suffix, suffix, kTxdSuffix) != 0) {
        return std::string();
    }
    const size_t start = img + sizeof(kImgSuffix) - 1;
    return legacyKey.substr(start, legacyKey.size() - suffix - start);
}

// The highest layer's folder wins; an unusable one hands over to the next
// lower layer.
std::unique_ptr<TextureSet> Select(const std::vector<Candidate>& candidates,
                                   const std::vector<vfs::Layer>& layers) {
    for (auto it = candidates.rbegin(); it != candidates.rend(); ++it) {
        auto set = std::make_unique<TextureSet>();
        set->layerName = layers[it->layer].name;
        std::string error;
        if (ReadTextureSet(it->directory, it->path, *set, error)) {
            return set;
        }
        core::Log("ui: %s (%s): %s; the folder is skipped", it->path.c_str(),
                  set->layerName.c_str(), error.c_str());
    }
    return nullptr;
}

// Size and FILETIME of the last write; false when the file does not exist.
bool FileFacts(const std::wstring& path, uint64_t& size, uint64_t& writeTime) {
    WIN32_FILE_ATTRIBUTE_DATA data = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) ||
        (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return false;
    }
    size = static_cast<uint64_t>(data.nFileSizeHigh) << 32 | data.nFileSizeLow;
    writeTime = static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32 |
                data.ftLastWriteTime.dwLowDateTime;
    return true;
}

const Index* WaitForIndex() {
    if (WaitForSingleObject(ReadyEvent(), kScanTimeoutMilliseconds) != WAIT_OBJECT_0) {
        static std::atomic<bool> logged = false;
        if (!logged.exchange(true)) {
            core::Log("ui: the texture folder scan did not finish in time; dictionaries load "
                      "from their TXD files");
        }
        return nullptr;
    }
    return g_index.load();
}

}  // namespace

bool IsTextureSetLocation(std::string_view logicalPath) {
    const std::string key = vfs::PathKey(logicalPath);
    for (const Root& root : kRoots) {
        if (root.depth == 0) {
            if (key == root.path) {
                return true;
            }
            continue;
        }
        const std::string prefix = std::string(root.path) + "/";
        if (key.compare(0, prefix.size(), prefix) != 0 || key.size() == prefix.size()) {
            continue;
        }
        const std::string rest = key.substr(prefix.size());
        const int segments = 1 + static_cast<int>(std::count(rest.begin(), rest.end(), '/'));
        return segments <= root.depth;
    }
    return false;
}

bool ReadTextureSet(const std::wstring& directory, const std::string& path, TextureSet& set,
                    std::string& error) {
    std::vector<uint8_t> text;
    if (!core::ReadWholeFile(directory + L"\\" + kManifestName, text) ||
        !core::ParseJson(reinterpret_cast<const char*>(text.data()), text.size(), set.manifest,
                         error)) {
        error = "asset.json cannot be read: " + error;
        return false;
    }
    set.manifestText.assign(text.begin(), text.end());
    const core::JsonValue& manifest = set.manifest;
    if (!manifest.IsObject() || manifest.NumberOr("formatVersion", 0.0) != 1.0 ||
        manifest.StringOr("type", "") != "textureSet") {
        error = "asset.json is not a textureSet of formatVersion 1";
        return false;
    }
    set.path = path;
    set.legacyKey = vfs::PathKey(manifest.StringOr("legacyTxd", ""));
    if (set.legacyKey.empty()) {
        error = "asset.json has no legacyTxd";
        return false;
    }
    set.slotName = StreamedSlotName(set.legacyKey);
    for (const std::wstring& file : core::ListFiles(directory, L"*.png")) {
        const std::string name = core::Narrow(file.substr(0, file.size() - 4));
        if (name.empty() || name.size() > kMaxTextureName) {
            core::Log("ui: %s/%s: texture names have 1-31 characters; ignored", set.path.c_str(),
                      core::Narrow(file).c_str());
            continue;
        }
        TextureFile entry = {name, directory + L"\\" + file};
        FileFacts(entry.path, entry.size, entry.writeTime);
        const std::wstring dds = directory + L"\\" + file.substr(0, file.size() - 4) + L".dds";
        if (FileFacts(dds, entry.ddsSize, entry.ddsWriteTime)) {
            entry.ddsPath = dds;
        }
        set.files.push_back(std::move(entry));
    }
    return true;
}

void ScanTextureSets(const std::wstring& gameDirectory) {
    const DWORD start = GetTickCount();
    std::vector<std::string> notes;
    const std::vector<vfs::Layer> layers =
        vfs::DiscoverLayers(gameDirectory, gameDirectory + L"\\cache", notes);
    std::map<std::string, std::vector<Candidate>> candidates;
    for (uint32_t layer = 0; layer < layers.size(); ++layer) {
        for (const Root& root : kRoots) {
            const std::wstring directory = layers[layer].root + L"\\" + Widen(root.path);
            if (root.depth > 0) {
                Walk(layer, directory, root.path, root.depth, candidates);
            } else if (core::FileExists(directory + L"\\" + kManifestName)) {
                candidates[vfs::PathKey(root.path)].push_back({layer, directory, root.path});
            }
        }
    }
    auto index = std::make_unique<Index>();
    index->layers = layers;
    size_t streamed = 0;
    for (const auto& [key, list] : candidates) {
        std::unique_ptr<TextureSet> set = Select(list, layers);
        if (!set) {
            continue;
        }
        const auto [found, inserted] = index->byFile.emplace(set->legacyKey, set.get());
        if (!inserted) {
            core::Log("ui: %s and %s both stand for %s; %s is used", found->second->path.c_str(),
                      set->path.c_str(), set->legacyKey.c_str(), found->second->path.c_str());
            continue;
        }
        if (set->layerName != layers.front().name) {
            core::Log("ui: %s comes from %s", set->path.c_str(), set->layerName.c_str());
        }
        streamed += set->slotName.empty() ? 0 : 1;
        index->sets.push_back(std::move(set));
    }
    core::Log("ui: %u texture folders, %u of them streamed dictionaries, %lu ms, game state %d",
              static_cast<unsigned>(index->sets.size()), static_cast<unsigned>(streamed),
              GetTickCount() - start, *reinterpret_cast<const int32_t*>(game::kGameState));
    g_index = index.release();
    SetEvent(ReadyEvent());
}

const TextureSet* FindByFile(std::string_view relativePath) {
    const Index* index = WaitForIndex();
    if (!index) {
        return nullptr;
    }
    auto found = index->byFile.find(vfs::PathKey(relativePath));
    return found != index->byFile.end() ? found->second : nullptr;
}

std::vector<std::wstring> FindEarlyFiles(std::string_view logicalPath) {
    std::vector<std::wstring> files;
    const Index* index = WaitForIndex();
    if (!index || !vfs::IsValidLogicalPath(logicalPath)) {
        return files;
    }
    std::wstring relative = Widen(std::string(logicalPath));
    std::replace(relative.begin(), relative.end(), L'/', L'\\');
    for (auto layer = index->layers.rbegin(); layer != index->layers.rend(); ++layer) {
        const std::wstring candidate = layer->root + L"\\" + relative;
        if (core::FileExists(candidate)) {
            files.push_back(candidate);
        }
    }
    return files;
}

std::vector<const TextureSet*> StreamedSets() {
    std::vector<const TextureSet*> sets;
    const Index* index = WaitForIndex();
    for (size_t i = 0; index && i < index->sets.size(); ++i) {
        if (!index->sets[i]->slotName.empty()) {
            sets.push_back(index->sets[i].get());
        }
    }
    return sets;
}

std::vector<const TextureSet*> FileSets() {
    std::vector<const TextureSet*> sets;
    const Index* index = WaitForIndex();
    for (size_t i = 0; index && i < index->sets.size(); ++i) {
        if (index->sets[i]->slotName.empty()) {
            sets.push_back(index->sets[i].get());
        }
    }
    return sets;
}

}  // namespace ui
