#include "collision/collision_cache.h"

#include "collision/col_entry.h"
#include "collision/glb_collision.h"
#include "cook/asset_stamps.h"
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
#include <map>
#include <mutex>
#include <sstream>
#include <vector>

namespace collision {
namespace {

constexpr wchar_t kSeedFolder[] = L"\\collision\\";
constexpr char kSourceTag[] = "source";
// The suffix of a member's asset stamp: its collision comes from the glb.
constexpr char kStampSuffix[] = "col";

// A file the seed's key names: its stamp and content hash.
struct FileHash {
    uint64_t size = 0;
    uint64_t writeTime = 0;
    std::string hash;
};

// "source <size> <time> <sha>", then "<entry> <asset path> <size> <time> <sha>"
// per member, keyed by "source" and "<entry> <asset path>".
using SeedKey = std::map<std::string, FileHash>;

SeedKey ReadSeedKey(const std::wstring& path) {
    SeedKey key;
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
        FileHash file;
        fields >> first;
        if (first != kSourceTag) {
            fields >> second;
        }
        if (fields >> file.size >> file.writeTime >> file.hash) {
            key[second.empty() ? first : first + " " + second] = file;
        }
    }
    return key;
}

// The recorded hash when size and write time still match, else the file's.
std::string HashOf(const SeedKey& recorded, const std::string& name, const std::wstring& path,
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

// Which file an archive streams: the source archive, the converter's seed
// or an archive compiled into the cook store.
enum class Bound : uint8_t { kSource, kSeed, kCompiled };

// What a resolved archive depended on, kept in the cook store so a later
// start binds the same file without reading the archive: the file bound (the
// seed with its size and write time) and each member asset in entry order
// with the stamp of its copy.
struct Resolution {
    Bound bound = Bound::kSource;
    std::wstring seed;
    uint64_t seedSize = 0;
    uint64_t seedTime = 0;
    std::vector<std::string> members;
    std::vector<uint64_t> stamps;
};

std::string ResolutionName(const std::string& archive) {
    return "collision/" + vfs::PathKey(archive) + ".resolution";
}

uint64_t ResolutionStamp(const registry::Content& content, const vfs::FileEntry& source) {
    return cook::Stamp("collision resolution")
        .Add(source.path)
        .Add(source.size)
        .Add(source.writeTime)
        .Add(WorldObjectsStamp(content))
        .Value();
}

std::string CompiledName(const std::string& archive) {
    return "collision/" + vfs::PathKey(archive);
}

uint64_t CompiledStamp(const vfs::FileEntry& source, const Resolution& resolution) {
    cook::Stamp stamp("collision archive");
    stamp.Add(source.path).Add(source.size).Add(source.writeTime);
    for (size_t i = 0; i < resolution.members.size(); ++i) {
        stamp.Add(resolution.members[i]).Add(resolution.stamps[i]);
    }
    return stamp.Value();
}

std::vector<uint8_t> WriteResolution(const Resolution& resolution) {
    std::vector<uint8_t> bytes;
    core::ByteWriter writer(bytes);
    writer.Value(resolution.bound);
    writer.String(core::Narrow(resolution.seed));
    writer.Value(resolution.seedSize);
    writer.Value(resolution.seedTime);
    writer.Value(static_cast<uint32_t>(resolution.members.size()));
    for (size_t i = 0; i < resolution.members.size(); ++i) {
        writer.String(resolution.members[i]);
        writer.Value(resolution.stamps[i]);
    }
    return bytes;
}

bool ReadResolution(const std::vector<uint8_t>& bytes, Resolution& resolution) {
    core::ByteReader reader(bytes.data(), bytes.size());
    std::string seed;
    uint32_t count = 0;
    if (!reader.Value(resolution.bound) || !reader.String(seed) ||
        !reader.Value(resolution.seedSize) || !reader.Value(resolution.seedTime) ||
        !reader.Value(count)) {
        return false;
    }
    resolution.seed = core::Widen(seed);
    for (uint32_t i = 0; i < count; ++i) {
        std::string key;
        uint64_t stamp = 0;
        if (!reader.String(key) || !reader.Value(stamp)) {
            return false;
        }
        resolution.members.push_back(std::move(key));
        resolution.stamps.push_back(stamp);
    }
    return reader.Ok();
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

// The file of a resolution: the seed while it is as it was, the compiled
// archive while the store has it.
bool BoundFile(const vfs::FileEntry& source, const std::string& archive,
               const Resolution& resolution, ArchiveFile& file) {
    uint64_t size = 0;
    uint64_t writeTime = 0;
    cook::CookedFile cooked;
    switch (resolution.bound) {
    case Bound::kSource:
        file = {source.physical, source.size};
        return true;
    case Bound::kSeed:
        file = {resolution.seed, resolution.seedSize};
        return FileStamp(resolution.seed, size, writeTime) && size == resolution.seedSize &&
               writeTime == resolution.seedTime;
    case Bound::kCompiled:
        if (!cook::Find(CompiledName(archive), CompiledStamp(source, resolution), cooked)) {
            return false;
        }
        file = {cooked.path, cooked.size};
        return true;
    }
    return false;
}

// The file a stored resolution binds, when every member asset is as it was.
bool ReuseResolution(const registry::Content& content, const vfs::FileEntry& source,
                     const std::string& archive, ArchiveFile& file) {
    std::vector<uint8_t> bytes;
    Resolution resolution;
    if (!cook::Load(ResolutionName(archive), ResolutionStamp(content, source), bytes) ||
        !ReadResolution(bytes, resolution)) {
        return false;
    }
    for (size_t i = 0; i < resolution.members.size(); ++i) {
        const registry::Asset* asset = content.assets.FindByPath(resolution.members[i]);
        if (!asset || AssetCollisionStamp(content, *asset) != resolution.stamps[i]) {
            return false;
        }
    }
    return BoundFile(source, archive, resolution, file);
}

// True when the converter's seed of the archive was made from the current
// source archive and member glbs.
bool SeedMatches(const vfs::FileEntry& source, const std::vector<const registry::Asset*>& members,
                 const std::wstring& seed) {
    const SeedKey recorded = ReadSeedKey(seed + L".key");
    if (recorded.empty() || !core::FileExists(seed)) {
        return false;
    }
    SeedKey current;
    current[kSourceTag] = {source.size, source.writeTime,
                           HashOf(recorded, kSourceTag, source.physical, source.size,
                                  source.writeTime)};
    for (size_t i = 0; i < members.size(); ++i) {
        if (const registry::Asset* asset = members[i]) {
            const std::string name = std::to_string(i) + " " + asset->key;
            current[name] = {asset->glbSize, asset->glbWriteTime,
                             HashOf(recorded, name, asset->glbPath, asset->glbSize,
                                    asset->glbWriteTime)};
        }
    }
    bool matches = recorded.size() == current.size();
    for (const auto& [name, file] : current) {
        const auto found = recorded.find(name);
        matches = matches && found != recorded.end() && found->second.hash == file.hash &&
                  !file.hash.empty();
    }
    return matches;
}

// The compiled archive from the cook store, compiled and written now when
// the store lacks it; false when it cannot be written.
bool CompiledFile(const vfs::FileEntry& source, const std::string& archive,
                  const std::vector<Entry>& entries,
                  const std::vector<const registry::Asset*>& members,
                  const Resolution& resolution, ArchiveFile& file) {
    const std::string name = CompiledName(archive);
    const uint64_t stamp = CompiledStamp(source, resolution);
    cook::CookedFile cooked;
    if (!cook::Find(name, stamp, cooked)) {
        const DWORD start = GetTickCount();
        size_t compiled = 0;
        const std::vector<uint8_t> bytes = Compile(entries, members, archive, compiled);
        if (!cook::SaveNow(name, stamp, bytes, cooked)) {
            core::Log("collision %s: the compiled archive cannot be written; streamed as it is",
                      archive.c_str());
            return false;
        }
        core::Log("collision %s: %u of %u entries compiled from glb assets in %lu ms",
                  archive.c_str(), static_cast<unsigned>(compiled),
                  static_cast<unsigned>(entries.size()), GetTickCount() - start);
    }
    file = {cooked.path, cooked.size};
    return true;
}

// Reads the archive, finds its members and binds the seed, the compiled
// archive or the source. False when the archive had members but falls back
// to the source, which is then not remembered.
bool ResolveFromArchive(const registry::Content& content, const vfs::FileEntry& source,
                        const std::string& archive, Resolution& resolution,
                        ArchiveFile& file) {
    file = {source.physical, source.size};
    std::vector<uint8_t> bytes;
    std::vector<Entry> entries;
    std::string error;
    if (!core::ReadWholeFile(source.physical, bytes) || !SplitArchive(bytes, entries, error)) {
        core::Log("collision %s: %s; streamed as it is", archive.c_str(),
                  error.empty() ? "cannot be read" : error.c_str());
        return true;
    }
    std::vector<const registry::Asset*> members(entries.size(), nullptr);
    for (size_t i = 0; i < entries.size(); ++i) {
        if ((members[i] = Member(content, entries[i])) != nullptr) {
            resolution.members.push_back(members[i]->key);
            resolution.stamps.push_back(AssetCollisionStamp(content, *members[i]));
        }
    }
    if (resolution.members.empty()) {
        return true;
    }
    const std::wstring seed = content.cacheDirectory + kSeedFolder + core::Widen(archive);
    if (SeedMatches(source, members, seed) &&
        FileStamp(seed, resolution.seedSize, resolution.seedTime)) {
        resolution.bound = Bound::kSeed;
        resolution.seed = seed;
        file = {seed, resolution.seedSize};
        return true;
    }
    resolution.bound = Bound::kCompiled;
    return CompiledFile(source, archive, entries, members, resolution, file);
}

}  // namespace

bool IsWorldObject(registry::AssetType type) {
    return type == registry::AssetType::kObject || type == registry::AssetType::kTimedObject ||
           type == registry::AssetType::kAnimatedObject;
}

uint64_t AssetCollisionStamp(const registry::Content& content, const registry::Asset& asset) {
    return cook::AssetStamp(content, asset, kStampSuffix, false);
}

ArchiveFile ResolveArchive(const registry::Content& content, const vfs::FileEntry& source) {
    const std::string archive(vfs::LastSegment(source.path));
    ArchiveFile file;
    if (ReuseResolution(content, source, archive, file)) {
        return file;
    }
    Resolution resolution;
    if (ResolveFromArchive(content, source, archive, resolution, file)) {
        cook::Save(ResolutionName(archive), ResolutionStamp(content, source),
                   WriteResolution(resolution));
    }
    return file;
}

}  // namespace collision
