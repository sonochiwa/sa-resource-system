#include "registry/manifest_reader.h"

#include "core/file.h"
#include "registry/ide_lines.h"
#include "vfs/logical_path.h"

#include <cmath>

namespace registry {
namespace {

constexpr double kSupportedFormatVersion = 1.0;
constexpr double kMaxModelId = 19999.0;
constexpr size_t kMaxBlockName = 15;

const vfs::FileEntry* FindFile(const vfs::AssetSource& source, const std::string& key) {
    for (const vfs::FileEntry& file : source.files) {
        if (vfs::PathKey(file.path) == key) {
            return &file;
        }
    }
    return nullptr;
}

bool ReadManifestText(const vfs::FileEntry& file, vfs::IndexCache& cache, std::string& text) {
    if (const std::string* cached =
            cache.Find(file.physical, file.size, file.writeTime, vfs::CacheKind::kManifest)) {
        text = *cached;
        return true;
    }
    std::vector<uint8_t> bytes;
    if (!core::ReadWholeFile(file.physical, bytes)) {
        return false;
    }
    text.assign(bytes.begin(), bytes.end());
    cache.Store(file.physical, file.size, file.writeTime, vfs::CacheKind::kManifest, text);
    return true;
}

bool ValidId(const core::JsonValue& value) {
    const double id = value.AsNumber(-1.0);
    return value.IsNumber() && id >= 0.0 && id <= kMaxModelId && std::floor(id) == id;
}

bool ReadLegacyIds(const core::JsonValue& manifest, bool slot, std::vector<int32_t>& ids,
                   std::string& error) {
    const core::JsonValue* legacy = manifest.Find("legacyId");
    if (!legacy) {
        return true;
    }
    if (legacy->IsArray()) {
        if (!slot) {
            error = "a legacyId array needs slot: true";
            return false;
        }
        for (const core::JsonValue& item : legacy->Items()) {
            if (!ValidId(item)) {
                error = "legacyId entries must be 0-19999";
                return false;
            }
            ids.push_back(static_cast<int32_t>(item.AsNumber(0.0)));
        }
        return !ids.empty();
    }
    if (!ValidId(*legacy)) {
        error = "legacyId must be 0-19999";
        return false;
    }
    ids.push_back(static_cast<int32_t>(legacy->AsNumber(0.0)));
    return true;
}

bool NeedsGlb(const Asset& asset) {
    return asset.type != AssetType::kTextureSet && !asset.slot;
}

void ReadVehicleFields(const core::JsonValue& manifest, Asset& asset) {
    asset.vehicleType = manifest.StringOr("vehicleType", "");
    if (const core::JsonValue* handling = manifest.Find("handling")) {
        asset.handlingName = handling->StringOr("legacyName", "");
    }
    if (const core::JsonValue* colors = manifest.Find("colors")) {
        for (const core::JsonValue& combination : colors->Items()) {
            std::vector<int> indices;
            for (const core::JsonValue& index : combination.Items()) {
                indices.push_back(static_cast<int>(index.AsNumber(0.0)));
            }
            asset.colors.push_back(std::move(indices));
        }
    }
    if (const core::JsonValue* upgrades = manifest.Find("upgrades")) {
        for (const core::JsonValue& upgrade : upgrades->Items()) {
            asset.upgrades.push_back(upgrade.AsString(""));
        }
    }
}

bool CheckName(const Asset& asset, std::string& error) {
    const size_t limit = asset.type == AssetType::kAnimationLibrary ? kMaxBlockName
                                                                     : kMaxModelName;
    if (asset.modelName.size() > limit) {
        error = "name " + asset.modelName + " is longer than " + std::to_string(limit) +
                " characters";
        return false;
    }
    // The name is a column of the generated IDE line.
    if (asset.modelName.empty() ||
        asset.modelName.find_first_of(" \t,") != std::string::npos) {
        error = "name '" + asset.modelName + "' is empty or has a separator";
        return false;
    }
    return true;
}

bool LocateGlb(const vfs::AssetSource& source, const std::string& key, Asset& asset,
               const std::string& model, std::string& error) {
    if (!NeedsGlb(asset)) {
        return true;
    }
    const std::string file =
        model.empty() ? std::string(vfs::LastSegment(asset.path)) + ".glb" : model;
    const vfs::FileEntry* glb = FindFile(source, key + "/" + vfs::PathKey(file));
    if (!glb || file.find('/') != std::string::npos) {
        error = "no model file " + file;
        return false;
    }
    asset.glbPath = glb->physical;
    asset.glbSize = glb->size;
    asset.glbWriteTime = glb->writeTime;
    return true;
}

}  // namespace

bool ReadAssetSource(const vfs::AssetEntry& entry, size_t sourceIndex,
                     const std::vector<vfs::Layer>& layers, vfs::IndexCache& cache,
                     ManifestRead& read, std::string& error) {
    const vfs::AssetSource& source = entry.sources[sourceIndex];
    const std::string key = vfs::PathKey(entry.path);
    const vfs::FileEntry* manifestFile = FindFile(source, key + "/asset.json");
    std::string text;
    if (!manifestFile || !ReadManifestText(*manifestFile, cache, text)) {
        error = "asset.json cannot be read";
        return false;
    }
    if (!core::ParseJson(text.data(), text.size(), read.manifest, error) ||
        !read.manifest.IsObject()) {
        error = "asset.json is not JSON: " + error;
        return false;
    }
    const core::JsonValue& manifest = read.manifest;
    Asset& asset = read.asset;
    if (manifest.NumberOr("formatVersion", 0.0) != kSupportedFormatVersion) {
        error = "formatVersion is not 1";
        return false;
    }
    if (!ParseType(manifest.StringOr("type", ""), asset.type)) {
        error = "unknown type " + manifest.StringOr("type", "");
        return false;
    }
    asset.path = entry.path;
    asset.key = key;
    // modelName names an engine model whose name has characters logical paths
    // do not allow (format.md 2.4); the last segment names every other one.
    asset.modelName = manifest.StringOr("modelName", "");
    if (asset.modelName.empty()) {
        asset.modelName = std::string(vfs::LastSegment(entry.path));
    }
    asset.layer = source.layer;
    asset.layerName = layers[source.layer].name;
    asset.directory = source.directory;
    asset.slot = manifest.BoolOr("slot", false);
    asset.loadedByName = manifest.BoolOr("loadedByName", false);
    asset.textureDictionary = manifest.StringOr("textureDictionary", "");
    asset.basedOn = manifest.StringOr("basedOn", "");
    asset.preload = manifest.BoolOr("preload", false);
    asset.cutscene = manifest.BoolOr("cutscene", false);
    if (asset.type == AssetType::kVehicle) {
        ReadVehicleFields(manifest, asset);
    }
    if (!CheckName(asset, error) || !ReadLegacyIds(manifest, asset.slot, read.legacyIds, error) ||
        !LocateGlb(source, key, asset, manifest.StringOr("model", ""), error)) {
        return false;
    }
    if (IdeSection(asset.type) && !asset.loadedByName) {
        const IdLookup anyPath = [](std::string_view) { return 0; };
        std::string tail;
        if (!BuildIdeTail(manifest, asset.type, anyPath, tail, error)) {
            return false;
        }
    }
    return true;
}

}  // namespace registry
