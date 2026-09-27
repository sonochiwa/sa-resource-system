#include "cook/asset_stamps.h"

#include "cook/cook_store.h"

#include <mutex>

namespace cook {
namespace {

constexpr char kTexturesFolder[] = "textures";

uint64_t TexturesStamp(const registry::Content& content) {
    static std::once_flag once;
    static uint64_t value = 0;
    std::call_once(once, [&content] {
        Stamp stamp(kTexturesFolder);
        for (const vfs::FileEntry* file : content.files.LooseFilesUnder(kTexturesFolder)) {
            stamp.Add(file->path).Add(file->size).Add(file->writeTime).Add(file->layer);
        }
        value = stamp.Value();
    });
    return value;
}

}  // namespace

std::string AssetCookName(const registry::Asset& asset, const char* suffix) {
    return asset.key + "." + suffix;
}

uint64_t AssetStamp(const registry::Content& content, const registry::Asset& asset,
                    const char* suffix, bool withTextures) {
    Stamp stamp(suffix);
    stamp.Add(asset.key).Add(asset.layer);
    const vfs::AssetEntry* entry = content.files.AssetContaining(asset.path + "/asset.json");
    if (entry) {
        for (const vfs::FileEntry& file : entry->Selected().files) {
            stamp.Add(file.path).Add(file.size).Add(file.writeTime);
        }
    } else {
        stamp.Add(asset.glbSize).Add(asset.glbWriteTime);
    }
    if (withTextures) {
        stamp.Add(TexturesStamp(content));
    }
    return stamp.Value();
}

}  // namespace cook
