#include "converter/convert/collision_seed.h"

#include "converter/ascii_text.h"
#include "converter/convert/object_archives.h"
#include "converter/convert/object_catalog.h"
#include "converter/convert/object_manifest.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/formats/collision.h"
#include "texture/cache_key.h"

#include <algorithm>
#include <cstdio>
#include <system_error>

namespace convert {
namespace {

constexpr const char* kCollisionCacheDir = "cache/collision";
constexpr const char* kCollisionContentDir = "collision";

// Size and write time as the loader's file index records them (FILETIME);
// zeros for a missing file, which makes the loader hash it instead.
std::string StampOf(const std::filesystem::path& path) {
    std::error_code code;
    const uintmax_t size = std::filesystem::file_size(path, code);
    if (code) {
        return "0 0";
    }
    const auto time = std::filesystem::last_write_time(path, code);
    return std::to_string(size) + " " +
           std::to_string(code ? 0 : time.time_since_epoch().count());
}

bool IsWorldObject(ObjectKind kind) {
    return kind == ObjectKind::Object || kind == ObjectKind::TimedObject ||
           kind == ObjectKind::AnimatedObject;
}

// The key line of an entry whose model has a converted glb, or empty.
std::string MemberLine(const ModelCatalog& catalog, const std::filesystem::path& base,
                       const std::string& entry, size_t index) {
    const ModelDefinition* definition = catalog.ByName(ToLowerAscii(entry));
    if (definition == nullptr || !IsWorldObject(definition->kind)) {
        return {};
    }
    const std::string path = ObjectAssetPath(*definition);
    const std::filesystem::path glb = base / std::filesystem::u8path(path) /
                                      std::filesystem::u8path(AssetSegment(definition->name) +
                                                              ".glb");
    std::vector<uint8_t> bytes;
    std::string error;
    if (!ReadFileBytes(glb, bytes, error)) {
        return {};
    }
    return std::to_string(index) + " " + ToLowerAscii(path) + " " + StampOf(glb) + " " +
           texture::ContentHash(bytes.data(), bytes.size()) + "\n";
}

bool SeedArchive(ArchiveSet& archives, const ModelCatalog& catalog,
                 const std::filesystem::path& outDir, const std::string& archive,
                 size_t& members, std::string& error) {
    std::vector<uint8_t> bytes;
    std::vector<formats::ColModel> entries;
    if (!archives.Read(archive, bytes, error)) {
        return false;
    }
    const formats::ParseStatus parsed =
        formats::ParseColFile({bytes.data(), bytes.size()}, entries);
    if (!parsed.Ok()) {
        error = parsed.message;
        return false;
    }
    const std::filesystem::path base = outDir / std::filesystem::u8path(kBaseContentDir);
    std::string key;
    for (size_t i = 0; i < entries.size(); ++i) {
        const std::string line = MemberLine(catalog, base, entries[i].name, i);
        members += line.empty() ? 0 : 1;
        key += line;
    }
    if (key.empty()) {
        return true;
    }
    const std::filesystem::path source =
        base / kCollisionContentDir / std::filesystem::u8path(archive);
    key = "source " + StampOf(source) + " " + texture::ContentHash(bytes.data(), bytes.size()) +
          "\n" + key;
    const std::filesystem::path cache = outDir / kCollisionCacheDir;
    std::error_code code;
    std::filesystem::create_directories(cache, code);
    return WriteFileBytes(cache / std::filesystem::u8path(archive), bytes.data(), bytes.size(),
                          error) &&
           WriteFileText(cache / std::filesystem::u8path(archive + ".key"), key, error);
}

}

int SeedCollisionAssets(const AssetOptions& options) {
    ModelCatalog catalog;
    ArchiveSet archives;
    std::string error;
    if (!catalog.Load(options.gameDir, error) || !archives.Open(options.gameDir, error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    size_t seeded = 0;
    size_t members = 0;
    const std::vector<std::string>& listed = options.collisionArchives;
    for (const std::string& archive : archives.EntriesWithExtension("col")) {
        const std::string lower = ToLowerAscii(archive);
        const std::string stem = lower.substr(0, lower.rfind('.'));
        if (!listed.empty() && std::find(listed.begin(), listed.end(), lower) == listed.end() &&
            std::find(listed.begin(), listed.end(), stem) == listed.end()) {
            continue;
        }
        const size_t before = members;
        if (!SeedArchive(archives, catalog, options.outDir, archive, members, error)) {
            std::printf("collision/%s: FAILED: %s\n", archive.c_str(), error.c_str());
            ++failures;
        } else if (members > before) {
            ++seeded;
        }
    }
    std::printf("collision cache: %zu archives seeded, %zu entries of converted objects\n",
                seeded, members);
    return failures;
}

}
