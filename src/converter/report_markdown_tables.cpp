#include "converter/report_markdown_tables.h"

#include "converter/markdown_text.h"
#include "converter/report_summary.h"
#include "converter/rw_ids.h"

#include <map>
#include <set>

namespace {

std::string NameOf(uint32_t id) {
    const char* name = ChunkName(id);
    return name != nullptr ? name : "(unknown)";
}

void AppendPluginTable(std::string& out, const char* title, const ChunkCounters& counters,
                       const Inventory& inventory) {
    out += "### " + std::string(title) + "\n\n";
    if (counters.plugins.empty()) {
        out += "No Extension holds any chunk.\n\n";
        return;
    }
    AppendTableHeader(out, {{"Owner"},
                            {"Plugin ID"},
                            {"Name"},
                            {"Occurrences", Align::Right},
                            {"Files", Align::Right},
                            {"librw"}});
    for (const auto& [pair, count] : counters.plugins) {
        AppendTableRow(out, {NameOf(pair.first), Code(FormatChunkId(pair.second)),
                             NameOf(pair.second), FormatCount(count),
                             FormatCount(counters.pluginFiles.at(pair)),
                             PluginSupportName(inventory.pluginSupport.at(pair))});
    }
    out += "\n";
}

void AppendParentTable(std::string& out, const char* title, const ChunkCounters& counters) {
    out += "### " + std::string(title) + "\n\n";
    AppendTableHeader(out, {{"Parent"}, {"Chunk"}, {"Count", Align::Right}});
    for (const auto& [pair, count] : counters.byParent) {
        const std::string parent =
            pair.first == kNoParent ? "(top level)" : NameOf(pair.first);
        AppendTableRow(out, {parent, Code(FormatChunkId(pair.second)) + " " + NameOf(pair.second),
                             FormatCount(count)});
    }
    out += "\n";
}

uint64_t CountOf(const std::map<uint32_t, uint64_t>& counts, uint32_t key) {
    const auto found = counts.find(key);
    return found != counts.end() ? found->second : 0;
}

}

void AppendPluginTables(std::string& out, const Inventory& inventory) {
    out += "## Plugin and extension IDs\n\n";
    out += "Every chunk found inside an Extension, keyed by the object that owns the "
           "Extension. The librw column says whether the headless librw build (stock "
           "RenderWare plugins only) reads the chunk or skips it as unknown.\n\n";
    AppendPluginTable(out, "DFF", inventory.dffChunks, inventory);
    AppendPluginTable(out, "TXD", inventory.txdChunks, inventory);
}

void AppendChunkTables(std::string& out, const Inventory& inventory) {
    out += "## Chunk types\n\n";
    std::set<uint32_t> types;
    for (const auto& entry : inventory.dffChunks.byType) {
        types.insert(entry.first);
    }
    for (const auto& entry : inventory.txdChunks.byType) {
        types.insert(entry.first);
    }
    AppendTableHeader(out,
                      {{"ID"}, {"Name"}, {"In DFF", Align::Right}, {"In TXD", Align::Right}});
    for (uint32_t type : types) {
        AppendTableRow(out, {Code(FormatChunkId(type)), NameOf(type),
                             FormatCount(CountOf(inventory.dffChunks.byType, type)),
                             FormatCount(CountOf(inventory.txdChunks.byType, type))});
    }
    out += "\n";

    out += "### DFF files by top-level chunks\n\n";
    std::map<std::string, size_t> layouts;
    for (const DffRecord& dff : inventory.dffs) {
        std::string layout;
        for (uint32_t type : dff.rootTypes) {
            layout += (layout.empty() ? "" : " + ") + NameOf(type);
        }
        ++layouts[layout];
    }
    AppendTableHeader(out, {{"Top-level chunks"}, {"Files", Align::Right}});
    for (const auto& [layout, count] : layouts) {
        AppendTableRow(out, {layout, FormatCount(count)});
    }
    out += "\n";

    AppendParentTable(out, "DFF chunks by parent", inventory.dffChunks);
    AppendParentTable(out, "TXD chunks by parent", inventory.txdChunks);

    out += "### Library versions stamped on chunks\n\n";
    std::set<uint32_t> versions;
    for (const auto& entry : inventory.dffChunks.versions) {
        versions.insert(entry.first);
    }
    for (const auto& entry : inventory.txdChunks.versions) {
        versions.insert(entry.first);
    }
    AppendTableHeader(out,
                      {{"Version"}, {"DFF chunks", Align::Right}, {"TXD chunks", Align::Right}});
    for (uint32_t version : versions) {
        AppendTableRow(out, {FormatLibraryVersion(version),
                             FormatCount(CountOf(inventory.dffChunks.versions, version)),
                             FormatCount(CountOf(inventory.txdChunks.versions, version))});
    }
    out += "\n";
}

void AppendSourceTables(std::string& out, const Inventory& inventory, const IdeCatalog& catalog) {
    out += "## Sources\n\n";
    AppendTableHeader(out, {{"Archive"}, {"Entries", Align::Right}, {"By extension"}});
    for (const ArchiveSummary& archive : inventory.archives) {
        std::string extensions;
        for (const auto& [extension, count] : archive.byExtension) {
            extensions += (extensions.empty() ? "" : ", ") + extension + " " + FormatCount(count);
        }
        if (!archive.error.empty()) {
            extensions = "error: " + archive.error;
        }
        AppendTableRow(out, {archive.name, FormatCount(archive.entries), extensions});
    }
    out += "\n";
    out += "IDE files loaded: " + FormatCount(catalog.files.size()) + ", missing: " +
           FormatCount(catalog.missingFiles.size()) + ". Model lines: " +
           FormatCount(catalog.models.size()) + " (";
    std::string sections;
    for (const auto& [section, count] : catalog.modelsBySection) {
        sections += (sections.empty() ? "" : ", ") + section + " " + FormatCount(count);
    }
    out += sections + "). `txdp` lines: " + FormatCount(catalog.explicitParents) +
           "; vehicle TXDs parented to `vehicle`: " + FormatCount(catalog.vehicleParents) + ".\n\n";
    for (const std::string& file : catalog.missingFiles) {
        out += "- Missing IDE: " + Code(file) + "\n";
    }
    for (const std::string& error : inventory.readErrors) {
        out += "- Read error: " + error + "\n";
    }
}
