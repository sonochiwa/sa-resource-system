#include "collision/collision_cache.h"

#include "collision/col_entry.h"
#include "collision/glb_collision.h"
#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "model/gltf_document.h"
#include "texture/cache_key.h"
#include "vfs/logical_path.h"

#include <windows.h>

#include <cstdio>
#include <map>
#include <mutex>
#include <sstream>
#include <vector>

namespace collision {
namespace {

constexpr wchar_t kCacheFolder[] = L"\\collision\\";
constexpr char kSourceTag[] = "source";

// A file the key names: its stamp and content hash.
struct Stamp {
    uint64_t size = 0;
    uint64_t writeTime = 0;
    std::string hash;
};

// "source <size> <time> <sha>", then "<entry> <asset path> <size> <time> <sha>"
// per member, keyed by "source" and "<entry> <asset path>".
using Key = std::map<std::string, Stamp>;

Key ReadKey(const std::wstring& path) {
    Key key;
    std::vector<uint8_t> bytes;
    if (!core::FileExists(path) || !core::ReadWholeFile(path, bytes)) {
        return key;
    }
    std::istringstream lines(std::string(bytes.begin(), bytes.end()));
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream fields(line);
        std::string first;
        std::string second;
        Stamp stamp;
        fields >> first;
        if (first != kSourceTag) {
            fields >> second;
        }
        if (fields >> stamp.size >> stamp.writeTime >> stamp.hash) {
            key[second.empty() ? first : first + " " + second] = stamp;
        }
    }
    return key;
}

std::vector<uint8_t> WriteKey(const Key& key) {
    std::string text;
    for (const auto& [name, stamp] : key) {
        char line[160];
        std::snprintf(line, sizeof(line), " %llu %llu %s\n",
                      static_cast<unsigned long long>(stamp.size),
                      static_cast<unsigned long long>(stamp.writeTime), stamp.hash.c_str());
        text += name + line;
    }
    return std::vector<uint8_t>(text.begin(), text.end());
}

// The recorded hash when size and write time still match, else the file's.
std::string HashOf(const Key& recorded, const std::string& name, const std::wstring& path,
                   uint64_t size, uint64_t writeTime) {
    const auto found = recorded.find(name);
    if (found != recorded.end() && found->second.size == size &&
        found->second.writeTime == writeTime) {
        return found->second.hash;
    }
    std::vector<uint8_t> bytes;
    return core::ReadWholeFile(path, bytes) ? texture::ContentHash(bytes.data(), bytes.size())
                                            : std::string();
}

bool IsWorldObject(registry::AssetType type) {
    return type == registry::AssetType::kObject || type == registry::AssetType::kTimedObject ||
           type == registry::AssetType::kAnimatedObject;
}

// The served world object asset an entry of the archive belongs to, by the
// entry's name; other assets may share a name (an animation library).
const registry::Asset* Member(const registry::Content& content, const Entry& entry) {
    static std::once_flag once;
    static std::map<std::string, const registry::Asset*> byName;
    std::call_once(once, [&content] {
        for (const registry::Asset& asset : content.assets.Assets()) {
            if (IsWorldObject(asset.type) && registry::IsServed(asset.type) &&
                !asset.glbPath.empty()) {
                byName.emplace(vfs::PathKey(asset.modelName), &asset);
            }
        }
    });
    const auto found = byName.find(vfs::PathKey(entry.name));
    return found != byName.end() ? found->second : nullptr;
}

// Entries of members from their glb, the others unchanged; a member whose
// glb fails keeps its archive entry.
std::vector<uint8_t> Compile(const std::vector<Entry>& entries,
                             const std::vector<const registry::Asset*>& members,
                             const std::string& archive, size_t& compiled) {
    std::vector<uint8_t> file;
    for (size_t i = 0; i < entries.size(); ++i) {
        const Entry& entry = entries[i];
        std::vector<uint8_t> bytes = entry.bytes;
        if (const registry::Asset* asset = members[i]) {
            model::GltfDocument document;
            Model model;
            std::string error;
            if (document.Load(asset->glbPath, error) && ReadGlbCollision(document, model, error)) {
                bytes = WriteCol3(entry.name, entry.modelId, model);
                ++compiled;
            } else {
                core::Log("collision %s: %s: %s; the archive entry is kept", archive.c_str(),
                          asset->path.c_str(), error.c_str());
            }
        }
        file.insert(file.end(), bytes.begin(), bytes.end());
    }
    return file;
}

}  // namespace

ArchiveFile ResolveArchive(const registry::Content& content, const vfs::FileEntry& source) {
    const ArchiveFile original{source.physical, source.size};
    const std::string archive(vfs::LastSegment(source.path));
    std::vector<uint8_t> bytes;
    std::vector<Entry> entries;
    std::string error;
    if (!core::ReadWholeFile(source.physical, bytes) || !SplitArchive(bytes, entries, error)) {
        core::Log("collision %s: %s; streamed as it is", archive.c_str(),
                  error.empty() ? "cannot be read" : error.c_str());
        return original;
    }
    std::vector<const registry::Asset*> members(entries.size(), nullptr);
    bool anyMember = false;
    for (size_t i = 0; i < entries.size(); ++i) {
        members[i] = Member(content, entries[i]);
        anyMember = anyMember || members[i];
    }
    if (!anyMember) {
        return original;
    }
    const std::wstring cachePath = content.cacheDirectory + kCacheFolder + core::Widen(archive);
    const std::wstring keyPath = cachePath + L".key";
    const Key recorded = ReadKey(keyPath);
    Key current;
    current[kSourceTag] = {source.size, source.writeTime,
                           HashOf(recorded, kSourceTag, source.physical, source.size,
                                  source.writeTime)};
    for (size_t i = 0; i < entries.size(); ++i) {
        if (const registry::Asset* asset = members[i]) {
            const std::string name = std::to_string(i) + " " + asset->key;
            current[name] = {asset->glbSize, asset->glbWriteTime,
                             HashOf(recorded, name, asset->glbPath, asset->glbSize,
                                    asset->glbWriteTime)};
        }
    }
    bool valid = recorded.size() == current.size() && core::FileExists(cachePath);
    for (const auto& [name, stamp] : current) {
        const auto found = recorded.find(name);
        valid = valid && found != recorded.end() && found->second.hash == stamp.hash &&
                !stamp.hash.empty();
    }
    if (!valid) {
        const DWORD start = GetTickCount();
        size_t compiled = 0;
        const std::vector<uint8_t> file = Compile(entries, members, archive, compiled);
        if (!core::WriteWholeFile(cachePath, file)) {
            core::Log("collision %s: the cache cannot be written; streamed as it is",
                      archive.c_str());
            return original;
        }
        core::Log("collision %s: %u of %u entries compiled from glb assets in %lu ms",
                  archive.c_str(), static_cast<unsigned>(compiled),
                  static_cast<unsigned>(entries.size()), GetTickCount() - start);
    }
    if (WriteKey(recorded) != WriteKey(current)) {
        core::WriteWholeFile(keyPath, WriteKey(current));
    }
    WIN32_FILE_ATTRIBUTE_DATA attributes = {};
    if (!GetFileAttributesExW(cachePath.c_str(), GetFileExInfoStandard, &attributes)) {
        core::Log("collision %s: the cache cannot be read (error %lu); streamed as it is",
                  archive.c_str(), GetLastError());
        return original;
    }
    return {cachePath, static_cast<uint64_t>(attributes.nFileSizeHigh) << 32 |
                           attributes.nFileSizeLow};
}

}  // namespace collision
