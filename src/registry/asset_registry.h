#pragma once

#include "registry/asset.h"
#include "registry/id_table.h"
#include "registry/upgrade_tables.h"
#include "vfs/file_index.h"
#include "vfs/index_cache.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace registry {

// Every asset of the virtual file system after layer selection, name and ID
// checks, with the IDE line each model needs.
class AssetRegistry {
public:
    // Reads every asset directory of the index. IDs of new paths come from
    // (and go to) `ids`. Notes report rejected copies, fallbacks, conflicts
    // and allocations.
    void Build(vfs::FileIndex& index, vfs::IndexCache& cache, IdTable& ids,
               std::vector<std::string>& notes);

    const std::vector<Asset>& Assets() const { return assets_; }
    // The vehicle upgrade tables built from the assets (registry/upgrade_tables.h).
    const UpgradeTables& Upgrades() const { return upgrades_; }
    const Asset* FindById(int32_t id) const;
    const Asset* FindByPath(std::string_view path) const;
    const Asset* FindByModelName(std::string_view name) const;
    // The vanilla vehicle (ID 400-611) a new vehicle's basedOn chain ends at,
    // following new vehicles; -1 when the chain leaves the vehicles or ends
    // without one.
    int32_t VanillaVehicleParent(const Asset& asset) const;
    // Moves the asset of a model ID to its next lower layer's copy (directory
    // and glb); nullptr when it has none left. Manifest data registered from
    // the selected copy stays.
    const Asset* UseLowerSource(int32_t modelId);

private:
    struct Candidate;

    void SelectSources(vfs::FileIndex& index, vfs::IndexCache& cache,
                       std::vector<Candidate>& candidates, std::vector<std::string>& notes);
    void AssignIds(std::vector<Candidate>& candidates, IdTable& ids,
                   std::vector<std::string>& notes);
    void Finish(std::vector<Candidate>& candidates, vfs::IndexCache& cache,
                std::vector<std::string>& notes);
    void ResolveHandlingNames(std::vector<std::string>& notes);
    void Index();

    std::vector<Asset> assets_;
    std::map<int32_t, size_t> byId_;
    std::map<std::string, size_t> byPath_;
    std::map<std::string, size_t> byName_;
    UpgradeTables upgrades_;
};

}  // namespace registry
