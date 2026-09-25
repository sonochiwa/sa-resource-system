#include "converter/texture_usage.h"

#include "converter/ascii_text.h"

#include <map>
#include <set>

namespace {

// The game follows parent links without a limit; the bound only stops cycles
// in malformed IDE files from looping forever.
constexpr size_t kMaxParentDepth = 16;

// Upper model count of each distribution bucket; the last bucket is open-ended.
constexpr uint32_t kBucketLimits[kUsageBucketCount - 1] = {1, 5, 20, 100};

struct TxdEntry {
    const TxdRecord* record = nullptr;
    std::map<std::string, size_t> textures;
};

class Analyzer {
public:
    Analyzer(const Inventory& source, const IdeCatalog& ide, UsageReport& output)
        : inventory(source), catalog(ide), report(output) {}

    void Run();

private:
    void IndexTxds();
    void BindModels();
    std::vector<const TxdEntry*> Chain(const std::string& txd) const;
    void ResolveModel(const ModelBinding& binding);
    void Summarize();

    const Inventory& inventory;
    const IdeCatalog& catalog;
    UsageReport& report;
    std::map<std::string, TxdEntry> txdIndex;
    std::set<std::string> txdsWithModels;
};

void Analyzer::Run() {
    IndexTxds();
    BindModels();
    for (const ModelBinding& binding : report.bindings) {
        ResolveModel(binding);
    }
    Summarize();
}

void Analyzer::IndexTxds() {
    for (const TxdRecord& record : inventory.txds) {
        auto [entry, inserted] = txdIndex.try_emplace(record.name);
        if (!inserted) {
            ++report.shadowedTxds;
            continue;
        }
        entry->second.record = &record;
        for (const NativeTexture& texture : record.textures) {
            const std::string key = ToLowerAscii(texture.name);
            if (entry->second.textures.count(key) != 0) {
                continue;
            }
            entry->second.textures[key] = report.textures.size();
            const uint64_t rgbaBytes = uint64_t{texture.width} * texture.height * 4;
            report.textures.push_back({&record, &texture, 0, rgbaBytes});
        }
    }
}

void Analyzer::BindModels() {
    std::map<std::string, const DffRecord*> dffIndex;
    for (const DffRecord& dff : inventory.dffs) {
        if (!dffIndex.try_emplace(dff.name, &dff).second) {
            ++report.shadowedDffs;
        }
    }
    std::set<std::string> ideNames;
    for (const IdeModel& model : catalog.models) {
        if (!ideNames.insert(model.model).second) {
            ++report.duplicateIdeModels;
            continue;
        }
        const auto dff = dffIndex.find(model.model);
        if (dff == dffIndex.end()) {
            report.ideModelsWithoutDff.push_back(model.model);
            continue;
        }
        report.bindings.push_back({model.model, model.txd, BindingOrigin::Ide, dff->second});
    }
    report.ideModels = ideNames.size();
    for (const auto& [name, dff] : dffIndex) {
        if (ideNames.count(name) != 0) {
            continue;
        }
        if (txdIndex.count(name) != 0) {
            report.bindings.push_back({name, name, BindingOrigin::SameNameTxd, dff});
        } else {
            report.bindings.push_back({name, std::string(), BindingOrigin::None, dff});
        }
    }
}

std::vector<const TxdEntry*> Analyzer::Chain(const std::string& txd) const {
    std::vector<const TxdEntry*> chain;
    std::set<std::string> visited;
    std::string current = txd;
    for (size_t depth = 0; depth < kMaxParentDepth && !current.empty(); ++depth) {
        if (!visited.insert(current).second) {
            break;
        }
        const auto entry = txdIndex.find(current);
        if (entry != txdIndex.end()) {
            chain.push_back(&entry->second);
        }
        const auto parent = catalog.txdParents.find(current);
        current = parent != catalog.txdParents.end() ? parent->second : std::string();
    }
    return chain;
}

void Analyzer::ResolveModel(const ModelBinding& binding) {
    const std::vector<const TxdEntry*> chain =
        binding.origin == BindingOrigin::None ? std::vector<const TxdEntry*>() : Chain(binding.txd);
    for (const TxdEntry* entry : chain) {
        txdsWithModels.insert(entry->record->name);
    }
    std::set<std::string> seenNames;
    std::set<size_t> modelTextures;
    for (const TextureReference& reference : binding.dff->textureRefs) {
        const std::string name = ToLowerAscii(reference.name);
        if (name.empty() || !seenNames.insert(name).second) {
            continue;
        }
        ++report.references;
        bool found = false;
        for (const TxdEntry* entry : chain) {
            const auto texture = entry->textures.find(name);
            if (texture != entry->textures.end()) {
                modelTextures.insert(texture->second);
                found = true;
                break;
            }
        }
        if (found) {
            ++report.resolved;
            continue;
        }
        UnresolvedReason reason = UnresolvedReason::NotInChain;
        if (binding.origin == BindingOrigin::None) {
            reason = UnresolvedReason::NoBinding;
        } else if (chain.empty()) {
            reason = UnresolvedReason::NoTxd;
        }
        report.unresolved.push_back(
            {binding.model, binding.txd, reference.name, reference.role, reason});
    }
    for (size_t index : modelTextures) {
        TextureUse& use = report.textures[index];
        ++use.models;
        ++report.embedded.textures;
        report.embedded.rgba += use.rgbaBytes;
        report.embedded.stored += use.texture->storedBytes;
    }
}

void Analyzer::Summarize() {
    for (const TextureUse& use : report.textures) {
        SizeTotals& totals = use.models > 0 ? report.unique : report.unused;
        ++totals.textures;
        totals.rgba += use.rgbaBytes;
        totals.stored += use.texture->storedBytes;
        if (use.models == 0) {
            continue;
        }
        size_t bucket = 0;
        while (bucket < kUsageBucketCount - 1 && use.models > kBucketLimits[bucket]) {
            ++bucket;
        }
        ++report.distribution[bucket];
    }
    for (const auto& [name, entry] : txdIndex) {
        if (txdsWithModels.count(name) == 0) {
            report.txdsWithoutModels.push_back(entry.record);
        }
    }
}

}

UsageReport AnalyzeTextureUsage(const Inventory& inventory, const IdeCatalog& catalog) {
    UsageReport report;
    Analyzer(inventory, catalog, report).Run();
    return report;
}

const char* UsageBucketLabel(size_t bucket) {
    constexpr const char* kLabels[kUsageBucketCount] = {"1", "2-5", "6-20", "21-100", ">100"};
    return bucket < kUsageBucketCount ? kLabels[bucket] : "";
}

const char* UnresolvedReasonText(UnresolvedReason reason) {
    switch (reason) {
    case UnresolvedReason::NoTxd:
        return "neither the model TXD nor any parent exists";
    case UnresolvedReason::NotInChain:
        return "texture is not in the model TXD or its parents";
    case UnresolvedReason::NoBinding:
        return "DFF has no IDE entry and no TXD of the same name";
    }
    return "";
}

const char* BindingOriginName(BindingOrigin origin) {
    switch (origin) {
    case BindingOrigin::Ide:
        return "ide";
    case BindingOrigin::SameNameTxd:
        return "same-name txd";
    case BindingOrigin::None:
        return "none";
    }
    return "";
}
