#include "registry/asset_reader.h"

#include "core/file.h"
#include "registry/glb_facts.h"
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

constexpr char kManifestName[] = "asset.json";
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

bool ReadFacts(const vfs::FileEntry& glb, vfs::IndexCache& cache, GlbFacts& facts,
               std::string& error) {
    const std::string* cached =
        cache.Find(glb.physical, glb.size, glb.writeTime, vfs::CacheKind::kGlbFacts);
    if (cached && DecodeGlbFacts(*cached, facts)) {
        return true;
    }
    if (!ReadGlbFacts(glb.physical, facts, error)) {
        return false;
    }
    cache.Store(glb.physical, glb.size, glb.writeTime, vfs::CacheKind::kGlbFacts,
                EncodeGlbFacts(facts));
    return true;
}

bool ReadLegacyId(const core::JsonValue& data, std::vector<int32_t>& ids, std::string& error) {
    const core::JsonValue* legacy = data.Find("legacyId");
    if (!legacy) {
        return true;
    }
    const double id = legacy->AsNumber(-1.0);
    if (!legacy->IsNumber() || id < 0.0 || id > kMaxModelId || std::floor(id) != id) {
        error = "legacyId must be 0-19999";
        return false;
    }
    ids.push_back(static_cast<int32_t>(id));
    return true;
}

bool ReadVehicleFields(const core::JsonValue& data, Asset& asset, std::string& error) {
    asset.vehicleType = data.StringOr("vehicleType", "");
    if (const core::JsonValue* handling = data.Find("handling")) {
        asset.handlingName = handling->StringOr("legacyName", "");
        if (!ReadHandlingDigests(*handling, asset.handling, error)) {
            return false;
        }
        asset.baseHandlingName = asset.handlingName;
        asset.baseHandling = asset.handling;
    }
    if (const core::JsonValue* colors = data.Find("colors")) {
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
    if (const core::JsonValue* upgrades = data.Find("upgrades")) {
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

bool ReadUpgradeFields(const core::JsonValue& data, Asset& asset, std::string& error) {
    UpgradePart& part = asset.upgrade;
    part.slot = data.StringOr("slot", "");
    uint8_t carMod = 0;
    bool replacesPart = false;
    if (!UpgradeSlotMod(part.slot, carMod, replacesPart)) {
        error = "slot '" + part.slot + "' is no upgrade slot";
        return false;
    }
    part.vehicles = Strings(data.Find("vehicles"));
    part.linked = data.StringOr("linkedUpgrade", "");
    if (const core::JsonValue* sets = data.Find("wheelSets")) {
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
    if (const core::JsonValue* shop = data.Find("shop")) {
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
    // The name is a column of the generated IDE line, which the game splits
    // at spaces (sscanf in CFileLoader::LoadObject, 0x5B3C60, and the other
    // IDE readers; the logical path already holds no comma).
    if (asset.modelName.find(' ') != std::string::npos) {
        error = "name '" + asset.modelName + "' holds a space, which ends a column of the "
                "game's IDE lines";
        return false;
    }
    return true;
}

// A texture folder's asset.json (format.md 13.4); its PNG files are the
// ui module's.
bool ReadTextureFolder(const vfs::AssetSource& source, const std::string& key,
                       vfs::IndexCache& cache, AssetRead& read, std::string& error) {
    const vfs::FileEntry* manifest = FindFile(source, key + "/" + kManifestName);
    std::string text;
    if (!manifest || !ReadManifestText(*manifest, cache, text)) {
        error = "asset.json cannot be read";
        return false;
    }
    if (!core::ParseJson(text.data(), text.size(), read.data, error) || !read.data.IsObject()) {
        error = "asset.json is not JSON: " + error;
        return false;
    }
    if (read.data.StringOr("type", "") != TypeName(AssetType::kTextureSet)) {
        error = "asset.json belongs only in texture folders (format.md 13.4); any other asset "
                "is a glb that carries its data on its root node";
        return false;
    }
    read.asset.type = AssetType::kTextureSet;
    return true;
}

bool ReadGlb(const vfs::AssetEntry& entry, const vfs::AssetSource& source,
             vfs::IndexCache& cache, AssetRead& read, std::string& error) {
    const vfs::FileEntry& glb = source.files.front();
    GlbFacts facts;
    if (!ReadFacts(glb, cache, facts, error) || !ParseAssetData(facts, read.data, error)) {
        return false;
    }
    Asset& asset = read.asset;
    asset.type = TypeOf(entry.category, read.data);
    asset.glbPath = glb.physical;
    asset.glbSize = glb.size;
    asset.glbWriteTime = glb.writeTime;
    asset.paintjobs = facts.variants;
    return true;
}

}  // namespace

void PrefetchAssetData(const vfs::FileIndex& index, vfs::IndexCache& cache) {
    constexpr unsigned kMaxThreads = 8;
    struct Missing {
        const vfs::FileEntry* file;
        bool glb;
    };
    std::vector<Missing> missing;
    for (const vfs::AssetEntry& entry : index.Assets()) {
        const std::string manifest = vfs::PathKey(entry.path) + "/" + kManifestName;
        for (const vfs::AssetSource& source : entry.sources) {
            const vfs::FileEntry* file =
                entry.IsDirectory() ? FindFile(source, manifest) : &source.files.front();
            const vfs::CacheKind kind =
                entry.IsDirectory() ? vfs::CacheKind::kManifest : vfs::CacheKind::kGlbFacts;
            if (file && !cache.Contains(file->physical, file->size, file->writeTime, kind)) {
                missing.push_back({file, !entry.IsDirectory()});
            }
        }
    }
    std::vector<std::string> payloads(missing.size());
    std::vector<char> read(missing.size(), 0);
    std::atomic<size_t> next = 0;
    const auto work = [&missing, &payloads, &read, &next] {
        for (size_t i = next++; i < missing.size(); i = next++) {
            if (missing[i].glb) {
                GlbFacts facts;
                std::string error;
                read[i] = ReadGlbFacts(missing[i].file->physical, facts, error) ? 1 : 0;
                payloads[i] = read[i] != 0 ? EncodeGlbFacts(facts) : std::string();
                continue;
            }
            std::vector<uint8_t> bytes;
            read[i] = core::ReadWholeFile(missing[i].file->physical, bytes) ? 1 : 0;
            payloads[i].assign(bytes.begin(), bytes.end());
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
            const vfs::FileEntry& file = *missing[i].file;
            cache.Store(file.physical, file.size, file.writeTime,
                        missing[i].glb ? vfs::CacheKind::kGlbFacts : vfs::CacheKind::kManifest,
                        std::move(payloads[i]));
        }
    }
}

bool ReadAssetSource(const vfs::AssetEntry& entry, size_t sourceIndex,
                     const std::vector<vfs::Layer>& layers, vfs::IndexCache& cache,
                     AssetRead& read, std::string& error) {
    const vfs::AssetSource& source = entry.sources[sourceIndex];
    const std::string key = vfs::PathKey(entry.path);
    Asset& asset = read.asset;
    asset.path = entry.path;
    asset.key = key;
    asset.modelName = std::string(vfs::LastSegment(entry.path));
    asset.layer = source.layer;
    asset.layerName = layers[source.layer].name;
    asset.directory = source.directory;
    if (entry.IsDirectory()) {
        return ReadTextureFolder(source, key, cache, read, error);
    }
    if (!ReadGlb(entry, source, cache, read, error)) {
        return false;
    }
    const core::JsonValue& data = read.data;
    asset.loadedByName = data.BoolOr("loadedByName", false);
    asset.textureDictionary = data.StringOr("textureDictionary", "");
    asset.basedOn = data.StringOr("basedOn", "");
    asset.preload = data.BoolOr("preload", false);
    asset.cutscene = data.BoolOr("cutscene", false);
    if (asset.type == AssetType::kVehicle && !ReadVehicleFields(data, asset, error)) {
        return false;
    }
    if (asset.type == AssetType::kUpgrade && !ReadUpgradeFields(data, asset, error)) {
        return false;
    }
    if (!CheckName(asset, error) || !ReadLegacyId(data, read.legacyIds, error)) {
        return false;
    }
    if (IdeSection(asset.type) && !asset.loadedByName) {
        const IdLookup anyPath = [](std::string_view) { return 0; };
        std::string tail;
        if (!BuildIdeTail(data, asset.type, anyPath, tail, error)) {
            return false;
        }
    }
    return true;
}

bool ReadAssetData(const Asset& asset, core::JsonValue& data, std::string& error) {
    GlbFacts facts;
    return ReadGlbFacts(asset.glbPath, facts, error) && ParseAssetData(facts, data, error);
}

}  // namespace registry
