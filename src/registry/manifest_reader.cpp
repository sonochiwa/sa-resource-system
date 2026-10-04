#include "registry/manifest_reader.h"

#include "core/file.h"
#include "registry/handling_plan.h"
#include "registry/ide_lines.h"
#include "registry/upgrade_tables.h"
#include "vfs/logical_path.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

namespace registry {
namespace {

constexpr double kSupportedFormatVersion = 1.0;
constexpr double kMaxModelId = 19999.0;
constexpr size_t kMaxBlockName = 15;
// carcols.dat gives a model pairs of palette indices (a car line) or
// quadruples (a car4 line), and CVehicleModelInfo::LoadVehicleColours
// (0x5B6890) stores each in a byte.
constexpr size_t kPairWidth = 2;
constexpr size_t kQuadWidth = 4;
constexpr double kMaxColourIndex = 255.0;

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

bool ReadVehicleFields(const core::JsonValue& manifest, Asset& asset, std::string& error) {
    asset.vehicleType = manifest.StringOr("vehicleType", "");
    if (const core::JsonValue* handling = manifest.Find("handling")) {
        asset.handlingName = handling->StringOr("legacyName", "");
        if (!ReadHandlingDigests(*handling, asset.handling, error)) {
            return false;
        }
        asset.baseHandlingName = asset.handlingName;
        asset.baseHandling = asset.handling;
    }
    if (const core::JsonValue* colors = manifest.Find("colors")) {
        for (const core::JsonValue& combination : colors->Items()) {
            std::vector<int> indices;
            for (const core::JsonValue& index : combination.Items()) {
                const double value = index.AsNumber(-1.0);
                if (!index.IsNumber() || std::floor(value) != value || value < 0.0 ||
                    value > kMaxColourIndex) {
                    indices.clear();
                    break;
                }
                indices.push_back(static_cast<int>(value));
            }
            const size_t width = asset.colors.empty() ? indices.size()
                                                      : asset.colors.front().size();
            if ((indices.size() != kPairWidth && indices.size() != kQuadWidth) ||
                indices.size() != width) {
                error = "colors needs combinations of 2 or of 4 palette indices 0-255, all of "
                        "one length";
                return false;
            }
            asset.colors.push_back(std::move(indices));
        }
    }
    if (const core::JsonValue* upgrades = manifest.Find("upgrades")) {
        for (const core::JsonValue& upgrade : upgrades->Items()) {
            asset.upgrades.push_back(upgrade.AsString(""));
        }
    }
    return true;
}

std::vector<std::string> Strings(const core::JsonValue* array) {
    std::vector<std::string> values;
    for (const core::JsonValue& item : array ? array->Items() : std::vector<core::JsonValue>()) {
        values.push_back(item.AsString(""));
    }
    return values;
}

bool ReadUpgradeFields(const core::JsonValue& manifest, Asset& asset, std::string& error) {
    UpgradePart& part = asset.upgrade;
    part.slot = manifest.StringOr("slot", "");
    uint8_t carMod = 0;
    bool replacesPart = false;
    if (!UpgradeSlotMod(part.slot, carMod, replacesPart)) {
        error = "slot '" + part.slot + "' is no upgrade slot";
        return false;
    }
    part.vehicles = Strings(manifest.Find("vehicles"));
    part.linked = manifest.StringOr("linkedUpgrade", "");
    if (const core::JsonValue* sets = manifest.Find("wheelSets")) {
        for (const core::JsonValue& entry : sets->Items()) {
            const double set = entry.NumberOr("set", -1.0);
            if (set < 0.0 || set >= static_cast<double>(kWheelSetCount)) {
                error = "wheelSets needs a set of 0-3";
                return false;
            }
            part.wheelSets.emplace_back(static_cast<int>(set),
                                        static_cast<int>(entry.NumberOr("position", -1.0)));
        }
    }
    if (const core::JsonValue* shop = manifest.Find("shop")) {
        part.sold = true;
        part.price = static_cast<int32_t>(shop->NumberOr("price", 0.0));
        part.nameTag = shop->StringOr("nameTag", "");
        part.name = shop->StringOr("name", "");
        part.garages = Strings(shop->Find("garages"));
    }
    return true;
}

bool CheckName(const Asset& asset, std::string& error) {
    const bool worldObject = asset.type == AssetType::kObject ||
                             asset.type == AssetType::kTimedObject ||
                             asset.type == AssetType::kAnimatedObject;
    const size_t limit = asset.type == AssetType::kAnimationLibrary ? kMaxBlockName
                         : worldObject                              ? kMaxWorldObjectName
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

void PrefetchManifests(const vfs::FileIndex& index, vfs::IndexCache& cache) {
    constexpr unsigned kMaxThreads = 8;
    std::vector<const vfs::FileEntry*> missing;
    for (const vfs::AssetEntry& entry : index.Assets()) {
        const std::string key = vfs::PathKey(entry.path) + "/asset.json";
        for (const vfs::AssetSource& source : entry.sources) {
            const vfs::FileEntry* file = FindFile(source, key);
            if (file && !cache.Contains(file->physical, file->size, file->writeTime,
                                        vfs::CacheKind::kManifest)) {
                missing.push_back(file);
            }
        }
    }
    std::vector<std::vector<uint8_t>> texts(missing.size());
    std::vector<char> read(missing.size(), 0);
    std::atomic<size_t> next = 0;
    const auto work = [&missing, &texts, &read, &next] {
        for (size_t i = next++; i < missing.size(); i = next++) {
            read[i] = core::ReadWholeFile(missing[i]->physical, texts[i]) ? 1 : 0;
        }
    };
    const unsigned threads = std::clamp(std::thread::hardware_concurrency(), 1u, kMaxThreads);
    std::vector<std::thread> pool;
    for (unsigned i = 1; i < threads && i < missing.size(); ++i) {
        pool.emplace_back(work);
    }
    work();
    for (std::thread& thread : pool) {
        thread.join();
    }
    for (size_t i = 0; i < missing.size(); ++i) {
        if (read[i] != 0) {
            const vfs::FileEntry& file = *missing[i];
            cache.Store(file.physical, file.size, file.writeTime, vfs::CacheKind::kManifest,
                        std::string(texts[i].begin(), texts[i].end()));
        }
    }
}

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
    // do not allow (format.md 4.1); the last segment names every other one.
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
    if (asset.type == AssetType::kVehicle && !ReadVehicleFields(manifest, asset, error)) {
        return false;
    }
    if (asset.type == AssetType::kUpgrade && !ReadUpgradeFields(manifest, asset, error)) {
        return false;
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
