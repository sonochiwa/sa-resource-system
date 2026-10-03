#include "registry/asset_registry.h"

#include "registry/glb_facts.h"
#include "registry/handling_plan.h"
#include "registry/ide_lines.h"
#include "registry/manifest_reader.h"
#include "vfs/logical_path.h"

#include <set>

namespace registry {

struct AssetRegistry::Candidate {
    ManifestRead read;
    // The ID the base layer pins for this path, -1 for a path new in a mod.
    int32_t inherited = -1;
    bool rejected = false;
};

namespace {

// The vanilla vehicle model IDs.
constexpr int32_t kFirstVehicleId = 400;
constexpr int32_t kLastVanillaVehicleId = 611;

bool HasModelIds(const Asset& asset) {
    return IdeSection(asset.type) != nullptr && !asset.loadedByName;
}

bool IsModelBearing(const Asset& asset) {
    return IdeSection(asset.type) != nullptr;
}

std::string Describe(const Asset& asset) {
    return asset.path + " (" + asset.layerName + ")";
}

// The base layer's copy of a path that mods replace, when it reads.
bool ReadBaseCopy(const vfs::AssetEntry& entry, const std::vector<vfs::Layer>& layers,
                  vfs::IndexCache& cache, ManifestRead& base) {
    std::string error;
    return entry.sources.size() >= 2 && entry.sources.back().layer == 0 &&
           ReadAssetSource(entry, entry.sources.size() - 1, layers, cache, base, error);
}

// The copies below the selected one whose manifests read and name a glb of
// the same asset type.
void AddLowerSources(const vfs::AssetEntry& entry, size_t selected,
                     const std::vector<vfs::Layer>& layers, vfs::IndexCache& cache,
                     Asset& asset) {
    if (asset.glbPath.empty()) {
        return;
    }
    for (size_t i = selected + 1; i < entry.sources.size(); ++i) {
        ManifestRead read;
        std::string error;
        if (!ReadAssetSource(entry, i, layers, cache, read, error) ||
            read.asset.type != asset.type || read.asset.glbPath.empty()) {
            continue;
        }
        asset.lower.push_back({read.asset.layer, read.asset.layerName, read.asset.directory,
                               read.asset.glbPath, read.asset.glbSize, read.asset.glbWriteTime});
    }
}

}  // namespace

void AssetRegistry::Build(vfs::FileIndex& index, vfs::IndexCache& cache, IdTable& ids,
                          std::vector<std::string>& notes) {
    assets_.clear();
    PrefetchManifests(index, cache);
    std::vector<Candidate> candidates;
    SelectSources(index, cache, candidates, notes);
    AssignIds(candidates, ids, notes);
    Finish(candidates, cache, notes);
    PlanHandling(assets_, notes);
    Index();
    BuildUpgradeTables(
        assets_, [this](std::string_view path) { return FindByPath(path); }, upgrades_, notes);
}

void AssetRegistry::SelectSources(vfs::FileIndex& index, vfs::IndexCache& cache,
                                  std::vector<Candidate>& candidates,
                                  std::vector<std::string>& notes) {
    const std::vector<vfs::Layer>& layers = index.Layers();
    for (vfs::AssetEntry& entry : index.Assets()) {
        ManifestRead base;
        const bool hasBase = ReadBaseCopy(entry, layers, cache, base);
        // The ID the base copy pins, or -1.
        const int32_t inherited =
            hasBase && base.legacyIds.size() == 1 ? base.legacyIds.front() : -1;
        for (size_t i = 0; i < entry.sources.size(); ++i) {
            Candidate candidate;
            candidate.inherited = inherited;
            std::string error;
            bool ok = ReadAssetSource(entry, i, layers, cache, candidate.read, error);
            if (ok && hasBase && base.asset.type == AssetType::kVehicle) {
                candidate.read.asset.baseHandlingName = base.asset.handlingName;
                candidate.read.asset.baseHandling = base.asset.handling;
            }
            const std::vector<int32_t>& legacy = candidate.read.legacyIds;
            if (ok && inherited >= 0 && !legacy.empty() && legacy.front() != inherited) {
                error = "legacyId " + std::to_string(legacy.front()) +
                        " differs from the inherited ID " + std::to_string(inherited);
                ok = false;
            }
            if (!ok) {
                const bool last = i + 1 == entry.sources.size();
                notes.push_back("error: " + entry.path + " (" +
                                layers[entry.sources[i].layer].name + "): " + error +
                                (last ? "; the asset is absent"
                                      : "; falls back to " +
                                            layers[entry.sources[i + 1].layer].name));
                continue;
            }
            entry.selected = i;
            AddLowerSources(entry, i, layers, cache, candidate.read.asset);
            candidates.push_back(std::move(candidate));
            break;
        }
    }

    std::map<std::string, size_t> names;
    for (size_t i = 0; i < candidates.size(); ++i) {
        const Asset& asset = candidates[i].read.asset;
        if (!IsModelBearing(asset)) {
            continue;
        }
        const auto [found, inserted] = names.emplace(vfs::PathKey(asset.modelName), i);
        if (inserted) {
            continue;
        }
        // A vanilla path keeps the name; otherwise the later path loses it.
        Candidate& first = candidates[found->second];
        Candidate& loser = first.inherited < 0 && first.read.legacyIds.empty() &&
                                   (candidates[i].inherited >= 0 ||
                                    !candidates[i].read.legacyIds.empty())
                               ? first
                               : candidates[i];
        loser.rejected = true;
        notes.push_back("error: " + Describe(loser.read.asset) + ": model name " +
                        asset.modelName + " is already used; the asset is absent");
        if (&loser == &first) {
            found->second = i;
        }
    }
}

void AssetRegistry::AssignIds(std::vector<Candidate>& candidates, IdTable& ids,
                              std::vector<std::string>& notes) {
    std::set<int32_t> used;
    const auto claim = [&](Candidate& candidate, const std::vector<int32_t>& wanted) {
        for (int32_t id : wanted) {
            if (used.count(id) != 0) {
                candidate.rejected = true;
                notes.push_back("error: " + Describe(candidate.read.asset) + ": ID " +
                                std::to_string(id) + " is used by another asset; the asset "
                                "is absent");
                return;
            }
        }
        used.insert(wanted.begin(), wanted.end());
        candidate.read.asset.ids = wanted;
    };

    // Pinned IDs first: base legacyIds and the IDs mods inherit with a path.
    for (Candidate& candidate : candidates) {
        Asset& asset = candidate.read.asset;
        if (candidate.rejected || !HasModelIds(asset)) {
            continue;
        }
        if (candidate.inherited >= 0) {
            claim(candidate, {candidate.inherited});
        } else if (asset.layer == 0 && !candidate.read.legacyIds.empty()) {
            claim(candidate, candidate.read.legacyIds);
        }
    }

    // A new path may request a free ID (open question 11, option B).
    for (Candidate& candidate : candidates) {
        Asset& asset = candidate.read.asset;
        if (candidate.rejected || !HasModelIds(asset) || !asset.ids.empty() ||
            candidate.read.legacyIds.empty()) {
            continue;
        }
        const int32_t id = candidate.read.legacyIds.front();
        if (IsReservedId(id)) {
            candidate.rejected = true;
            notes.push_back("error: " + Describe(asset) + ": requested ID " +
                            std::to_string(id) + " is reserved; the asset is absent");
            continue;
        }
        notes.push_back("warning: " + Describe(asset) + " requests ID " + std::to_string(id));
        claim(candidate, candidate.read.legacyIds);
        asset.newId = !candidate.rejected;
        if (asset.newId) {
            ids.Assign(asset.key, id);
        }
    }

    // Remaining new paths keep their recorded ID or get a free one. Recorded
    // IDs of paths that are absent now stay reserved, so a disabled mod gets
    // its IDs back.
    std::set<int32_t> reserved = used;
    for (const auto& [key, id] : ids.Entries()) {
        reserved.insert(id);
    }
    for (Candidate& candidate : candidates) {
        Asset& asset = candidate.read.asset;
        if (candidate.rejected || !HasModelIds(asset) || !asset.ids.empty()) {
            continue;
        }
        int32_t id = ids.Find(asset.key);
        if (id < 0 || used.count(id) != 0 || IsReservedId(id)) {
            id = AllocateId(reserved);
            if (id < 0) {
                candidate.rejected = true;
                notes.push_back("error: " + Describe(asset) + ": no free model ID left");
                continue;
            }
            notes.push_back(Describe(asset) + ": new model ID " + std::to_string(id));
            ids.Assign(asset.key, id);
        }
        reserved.insert(id);
        used.insert(id);
        asset.ids = {id};
        asset.newId = true;
    }
}

void AssetRegistry::Finish(std::vector<Candidate>& candidates, vfs::IndexCache& cache,
                           std::vector<std::string>& notes) {
    std::map<std::string, int32_t> idByPath;
    for (const Candidate& candidate : candidates) {
        if (!candidate.rejected) {
            idByPath[candidate.read.asset.key] = candidate.read.asset.Id();
        }
    }
    const IdLookup lookup = [&idByPath](std::string_view path) {
        auto found = idByPath.find(vfs::PathKey(path));
        return found != idByPath.end() ? found->second : -1;
    };
    for (Candidate& candidate : candidates) {
        Asset& asset = candidate.read.asset;
        if (candidate.rejected) {
            continue;
        }
        std::string error;
        if (HasModelIds(asset) &&
            !BuildIdeTail(candidate.read.manifest, asset.type, lookup, asset.ideTail, error)) {
            notes.push_back("error: " + Describe(asset) + ": " + error + "; the asset is absent");
            continue;
        }
        if (!asset.basedOn.empty()) {
            asset.parentId = lookup(asset.basedOn);
            if (asset.parentId < 0) {
                notes.push_back("warning: " + Describe(asset) + ": basedOn " + asset.basedOn +
                                " is not a known asset; ignored");
            }
        }
        if (asset.type == AssetType::kVehicle && !asset.glbPath.empty()) {
            GlbFacts facts;
            const std::string* cached =
                cache.Find(asset.glbPath, asset.glbSize, asset.glbWriteTime,
                           vfs::CacheKind::kGlbFacts);
            if (!cached || !DecodeGlbFacts(*cached, facts)) {
                if (!ReadGlbFacts(asset.glbPath, facts, error)) {
                    notes.push_back("error: " + Describe(asset) + ": " + error +
                                    "; the asset is absent");
                    continue;
                }
                cache.Store(asset.glbPath, asset.glbSize, asset.glbWriteTime,
                            vfs::CacheKind::kGlbFacts, EncodeGlbFacts(facts));
            }
            asset.paintjobs = facts.variants;
        }
        assets_.push_back(std::move(asset));
    }
}

void AssetRegistry::Index() {
    byId_.clear();
    byPath_.clear();
    byName_.clear();
    for (size_t i = 0; i < assets_.size(); ++i) {
        for (int32_t id : assets_[i].ids) {
            byId_[id] = i;
        }
        byPath_[assets_[i].key] = i;
        byName_.emplace(vfs::PathKey(assets_[i].modelName), i);
    }
}

const Asset* AssetRegistry::FindById(int32_t id) const {
    auto found = byId_.find(id);
    return found != byId_.end() ? &assets_[found->second] : nullptr;
}

const Asset* AssetRegistry::FindByPath(std::string_view path) const {
    auto found = byPath_.find(vfs::PathKey(path));
    return found != byPath_.end() ? &assets_[found->second] : nullptr;
}

const Asset* AssetRegistry::FindByModelName(std::string_view name) const {
    auto found = byName_.find(vfs::PathKey(name));
    return found != byName_.end() ? &assets_[found->second] : nullptr;
}

const Asset* AssetRegistry::UseLowerSource(int32_t modelId) {
    auto found = byId_.find(modelId);
    if (found == byId_.end()) {
        return nullptr;
    }
    Asset& asset = assets_[found->second];
    if (asset.lower.empty()) {
        return nullptr;
    }
    LowerSource next = std::move(asset.lower.front());
    asset.lower.erase(asset.lower.begin());
    asset.layer = next.layer;
    asset.layerName = std::move(next.layerName);
    asset.directory = std::move(next.directory);
    asset.glbPath = std::move(next.glbPath);
    asset.glbSize = next.glbSize;
    asset.glbWriteTime = next.glbWriteTime;
    return &asset;
}

int32_t AssetRegistry::VanillaVehicleParent(const Asset& asset) const {
    const Asset* current = &asset;
    for (size_t depth = 0; depth < assets_.size(); ++depth) {
        const int32_t parent = current->parentId;
        const Asset* next = FindById(parent);
        if (parent < 0 || (next && next->type != AssetType::kVehicle)) {
            return -1;
        }
        if (!next || !next->newId) {
            return parent >= kFirstVehicleId && parent <= kLastVanillaVehicleId ? parent : -1;
        }
        current = next;
    }
    return -1;
}

}  // namespace registry
