#include "registry/asset_registry.h"

#include "registry/glb_facts.h"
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

bool HasModelIds(const Asset& asset) {
    return IdeSection(asset.type) != nullptr && !asset.loadedByName;
}

bool IsModelBearing(const Asset& asset) {
    return IdeSection(asset.type) != nullptr;
}

std::string Describe(const Asset& asset) {
    return asset.path + " (" + asset.layerName + ")";
}

// The ID the base copy of a path pins, or -1.
int32_t InheritedId(const vfs::AssetEntry& entry, const std::vector<vfs::Layer>& layers,
                    vfs::IndexCache& cache) {
    if (entry.sources.size() < 2 || entry.sources.back().layer != 0) {
        return -1;
    }
    ManifestRead base;
    std::string error;
    if (!ReadAssetSource(entry, entry.sources.size() - 1, layers, cache, base, error) ||
        base.legacyIds.size() != 1) {
        return -1;
    }
    return base.legacyIds.front();
}

}  // namespace

void AssetRegistry::Build(vfs::FileIndex& index, vfs::IndexCache& cache, IdTable& ids,
                          std::vector<std::string>& notes) {
    assets_.clear();
    std::vector<Candidate> candidates;
    SelectSources(index, cache, candidates, notes);
    AssignIds(candidates, ids, notes);
    Finish(candidates, cache, notes);
    Index();
    ResolveHandlingNames(notes);
}

void AssetRegistry::SelectSources(vfs::FileIndex& index, vfs::IndexCache& cache,
                                  std::vector<Candidate>& candidates,
                                  std::vector<std::string>& notes) {
    const std::vector<vfs::Layer>& layers = index.Layers();
    for (vfs::AssetEntry& entry : index.Assets()) {
        const int32_t inherited = InheritedId(entry, layers, cache);
        for (size_t i = 0; i < entry.sources.size(); ++i) {
            Candidate candidate;
            candidate.inherited = inherited;
            std::string error;
            bool ok = ReadAssetSource(entry, i, layers, cache, candidate.read, error);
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

// handling.cfg keeps its vanilla lines (format.md 14.2), so a new vehicle can
// only name a line some vehicle with a vanilla ID names. A new vehicle naming
// another one takes its basedOn parent's line, which it then shares.
void AssetRegistry::ResolveHandlingNames(std::vector<std::string>& notes) {
    std::set<std::string> known;
    for (const Asset& asset : assets_) {
        if (asset.type == AssetType::kVehicle && !asset.newId) {
            known.insert(asset.handlingName);
        }
    }
    for (Asset& asset : assets_) {
        if (asset.type != AssetType::kVehicle || !asset.newId ||
            known.count(asset.handlingName) != 0) {
            continue;
        }
        const Asset* parent = FindById(asset.parentId);
        const size_t start = asset.ideTail.find(' ') + 1;
        const size_t end = asset.ideTail.find(' ', start);
        if (!parent || parent->type != AssetType::kVehicle || start == 0 ||
            end == std::string::npos) {
            notes.push_back("error: " + Describe(asset) + ": handling " + asset.handlingName +
                            " is no handling.cfg line and there is no basedOn vehicle; the "
                            "asset is absent");
            asset.ids.clear();
            continue;
        }
        notes.push_back("warning: " + Describe(asset) + ": handling " + asset.handlingName +
                        " is no handling.cfg line; it uses " + parent->handlingName +
                        " of its basedOn parent");
        asset.ideTail.replace(start, end - start, parent->handlingName);
        asset.handlingName = parent->handlingName;
    }
    Index();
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

}  // namespace registry
