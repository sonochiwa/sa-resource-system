#include "native/asset_stamps.h"

#include "native/native_store.h"

#include <mutex>

namespace native {
namespace {

constexpr char kTexturesFolder[] = "textures";

// The content is scanned once per process (registry::ScanContent), so the
// first call's value holds for every later one.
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

std::string CopyName(const registry::Asset& asset, const std::string& layerName,
                     const char* suffix) {
    return asset.key + "@" + layerName + "." + suffix;
}

// The layer's copy of the asset is its glb; the images it names by uri lie
// under textures (format.md 13.1).
uint64_t CopyStamp(const registry::Content& content, const registry::Asset& asset,
                   uint32_t layer, uint64_t glbSize, uint64_t glbWriteTime, const char* suffix,
                   bool withTextures) {
    Stamp stamp(suffix);
    stamp.Add(asset.key).Add(layer).Add(glbSize).Add(glbWriteTime);
    if (withTextures) {
        stamp.Add(TexturesStamp(content));
    }
    return stamp.Value();
}

}  // namespace

std::string AssetNativeName(const registry::Asset& asset, const char* suffix) {
    return CopyName(asset, asset.layerName, suffix);
}

uint64_t AssetStamp(const registry::Content& content, const registry::Asset& asset,
                    const char* suffix, bool withTextures) {
    return CopyStamp(content, asset, asset.layer, asset.glbSize, asset.glbWriteTime, suffix,
                     withTextures);
}

std::vector<Target> AssetTargets(const registry::Content& content, const registry::Asset& asset,
                                 const char* suffix, bool withTextures) {
    std::vector<Target> targets = {
        {AssetNativeName(asset, suffix), AssetStamp(content, asset, suffix, withTextures)}};
    for (const registry::LowerSource& lower : asset.lower) {
        targets.push_back({CopyName(asset, lower.layerName, suffix),
                           CopyStamp(content, asset, lower.layer, lower.glbSize,
                                     lower.glbWriteTime, suffix, withTextures)});
    }
    return targets;
}

}  // namespace native
