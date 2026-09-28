#include "collision/collision_cache.h"

#include "collision/col_entry.h"
#include "collision/glb_collision.h"
#include "cook/cook_store.h"
#include "core/byte_stream.h"
#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "model/gltf_document.h"
#include "texture/cache_key.h"
#include "vfs/logical_path.h"

#include <windows.h>

#include <algorithm>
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

// Every served world object's key: an entry of an archive becomes a member
// only when an asset of its name appears or goes.
uint64_t WorldObjectsStamp(const registry::Content& content) {
    static std::once_flag once;
    static uint64_t value = 0;
    std::call_once(once, [&content] {
        cook::Stamp stamp("world objects");
        for (const registry::Asset& asset : content.assets.Assets()) {
            if (IsWorldObject(asset.type) && registry::IsServed(asset.type) &&
                !asset.glbPath.empty()) {
                stamp.Add(asset.key);
            }
        }
        value = stamp.Value();
    });
    return value;
}

// What a resolved archive depended on, kept in the cook store so a later
// start binds the same file without reading the archive: the file bound
// (empty for the source itself) with its size and write time, and each
// member glb by asset key, size and write time.
struct Resolution {
    std::wstring path;
    uint64_t size = 0;
    uint64_t writeTime = 0;
    std::vector<std::string> members;
    std::vector<uint64_t> memberSizes;
    std::vector<uint64_t> memberTimes;
};

std::string ResolutionName(const std::string& archive) {
    return "collision/" + vfs::PathKey(archive) + ".resolution";
}

uint64_t ResolutionStamp(const registry::Content& content, const vfs::FileEntry& source) {
    return cook::Stamp("collision")
        .Add(source.path)
        .Add(source.size)
        .Add(source.writeTime)
        .Add(WorldObjectsStamp(content))
        .Value();
}

std::vector<uint8_t> WriteResolution(const Resolution& resolution) {
    std::vector<uint8_t> bytes;
    core::ByteWriter writer(bytes);
    writer.String(core::Narrow(resolution.path));
    writer.Value(resolution.size);
    writer.Value(resolution.writeTime);
    writer.Value(static_cast<uint32_t>(resolution.members.size()));
    for (size_t i = 0; i < resolution.members.size(); ++i) {
        writer.String(resolution.members[i]);
        writer.Value(resolution.memberSizes[i]);
        writer.Value(resolution.memberTimes[i]);
    }
    return bytes;
}

bool FileStamp(const std::wstring& path, uint64_t& size, uint64_t& writeTime) {
    WIN32_FILE_ATTRIBUTE_DATA attributes = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes)) {
        return false;
    }
    size = static_cast<uint64_t>(attributes.nFileSizeHigh) << 32 | attributes.nFileSizeLow;
    writeTime = static_cast<uint64_t>(attributes.ftLastWriteTime.dwHighDateTime) << 32 |
                attributes.ftLastWriteTime.dwLowDateTime;
    return true;
}

// The file a stored resolution binds, when every member glb and the file
// itself are as they were.
bool ReuseResolution(const registry::Content& content, const vfs::FileEntry& source,
                     const std::string& archive, ArchiveFile& file) {
    std::vector<uint8_t> bytes;
    if (!cook::Load(ResolutionName(archive), ResolutionStamp(content, source), bytes)) {
        return false;
    }
    core::ByteReader reader(bytes.data(), bytes.size());
    std::string path;
    uint64_t size = 0;
    uint64_t writeTime = 0;
    uint32_t count = 0;
    if (!reader.String(path) || !reader.Value(size) || !reader.Value(writeTime) ||
        !reader.Value(count)) {
        return false;
    }
    for (uint32_t i = 0; i < count; ++i) {
        std::string key;
        uint64_t memberSize = 0;
        uint64_t memberTime = 0;
        const registry::Asset* asset = reader.String(key) && reader.Value(memberSize) &&
                                               reader.Value(memberTime)
                                           ? content.assets.FindByPath(key)
                                           : nullptr;
        if (!asset || asset->glbSize != memberSize || asset->glbWriteTime != memberTime) {
            return false;
        }
    }
    if (path.empty()) {
        file = {source.physical, source.size};
        return reader.Ok();
    }
    uint64_t currentSize = 0;
    uint64_t currentTime = 0;
    file = {core::Widen(path), size};
    return reader.Ok() && FileStamp(file.path, currentSize, currentTime) &&
           currentSize == size && currentTime == writeTime;
}

void StoreResolution(const registry::Content& content, const vfs::FileEntry& source,
                     const std::string& archive, const ArchiveFile& file,
                     const std::vector<const registry::Asset*>& members) {
    Resolution resolution;
    if (file.path != source.physical) {
        resolution.path = file.path;
        if (!FileStamp(file.path, resolution.size, resolution.writeTime)) {
            return;
        }
    }
    for (const registry::Asset* asset : members) {
        if (asset) {
            resolution.members.push_back(asset->key);
            resolution.memberSizes.push_back(asset->glbSize);
            resolution.memberTimes.push_back(asset->glbWriteTime);
        }
    }
    cook::Save(ResolutionName(archive), ResolutionStamp(content, source),
               WriteResolution(resolution));
}

// Reads the archive, finds its members and compiles or reuses the cached
// archive (the converter seeds it with the vanilla bytes).
ArchiveFile ResolveFromArchive(const registry::Content& content, const vfs::FileEntry& source,
                               const std::string& archive,
                               std::vector<const registry::Asset*>& members) {
    const ArchiveFile original{source.physical, source.size};
    std::vector<uint8_t> bytes;
    std::vector<Entry> entries;
    std::string error;
    if (!core::ReadWholeFile(source.physical, bytes) || !SplitArchive(bytes, entries, error)) {
        core::Log("collision %s: %s; streamed as it is", archive.c_str(),
                  error.empty() ? "cannot be read" : error.c_str());
        return original;
    }
    members.assign(entries.size(), nullptr);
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

}  // namespace

ArchiveFile ResolveArchive(const registry::Content& content, const vfs::FileEntry& source) {
    const std::string archive(vfs::LastSegment(source.path));
    ArchiveFile file;
    if (ReuseResolution(content, source, archive, file)) {
        return file;
    }
    std::vector<const registry::Asset*> members;
    file = ResolveFromArchive(content, source, archive, members);
    // A member whose archive could not be compiled or cached is tried again
    // next time.
    const bool fellBack = file.path == source.physical &&
                          std::any_of(members.begin(), members.end(),
                                      [](const registry::Asset* asset) { return asset; });
    if (!fellBack) {
        StoreResolution(content, source, archive, file, members);
    }
    return file;
}

}  // namespace collision
