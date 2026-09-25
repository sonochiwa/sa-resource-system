#include "converter/report_markdown.h"

#include "converter/ascii_text.h"
#include "converter/markdown_text.h"
#include "converter/report_markdown_tables.h"
#include "converter/report_parsers.h"
#include "converter/report_summary.h"

#include <algorithm>
#include <map>
#include <utility>

namespace {

constexpr size_t kTopTextures = 25;
constexpr size_t kTopGroups = 15;

std::string SourceBreakdown(const LoadTotals& totals) {
    std::string text;
    for (const auto& [source, count] : totals.filesBySource) {
        text += (text.empty() ? "" : ", ") + source + " " + FormatCount(count);
    }
    return text;
}

std::string SizePair(const SizeTotals& totals) {
    return "RGBA " + FormatMebibytes(totals.rgba) + ", stored " + FormatMebibytes(totals.stored);
}

// Sorts a count map by descending count and keeps the first entries.
std::vector<std::pair<std::string, size_t>> TopEntries(const std::map<std::string, size_t>& counts,
                                                       size_t limit) {
    std::vector<std::pair<std::string, size_t>> entries(counts.begin(), counts.end());
    std::stable_sort(entries.begin(), entries.end(),
                     [](const auto& a, const auto& b) { return a.second > b.second; });
    if (entries.size() > limit) {
        entries.resize(limit);
    }
    return entries;
}

void AppendKeyNumbers(std::string& out, const ReportSummary& summary, const UsageReport& usage,
                      const FormatStats& formats) {
    out += "## Key numbers\n\n";
    AppendTableHeader(out, {{"Measure"}, {"Value"}});
    AppendTableRow(out, {"DFF files", FormatCount(summary.dff.files) + " (" +
                                          SourceBreakdown(summary.dff) + ")"});
    AppendTableRow(out, {"TXD files", FormatCount(summary.txd.files) + " (" +
                                          SourceBreakdown(summary.txd) + ")"});
    AppendTableRow(out, {"Textures in TXDs", FormatCount(summary.nativeTextures)});
    AppendTableRow(out, {"Chunk walk errors", "DFF " + FormatCount(summary.dff.scanErrors) +
                                                  ", TXD " + FormatCount(summary.txd.scanErrors)});
    AppendTableRow(out, {"GTA data parser failures", FormatCount(CountParserFailures(formats))});
    AppendTableRow(out, {"DFFs loaded by librw", FormatCount(summary.dff.librwLoaded) + " of " +
                                                     FormatCount(summary.dff.files)});
    AppendTableRow(out, {"TXDs loaded by librw", FormatCount(summary.txd.librwLoaded) + " of " +
                                                     FormatCount(summary.txd.files)});
    AppendTableRow(out, {"Textures decoded to RGBA",
                         FormatCount(summary.texturesDecoded) + " of " +
                             FormatCount(summary.texturesDecoded + summary.texturesDecodeFailed) +
                             " (" + FormatCount(summary.texturesPaletteExpanded) +
                             " palettized, expanded outside librw)"});
    AppendTableRow(out, {"Distinct IDE models", FormatCount(usage.ideModels) + " (" +
                                                    FormatCount(usage.ideModelsWithoutDff.size()) +
                                                    " without a DFF)"});
    AppendTableRow(out, {"Models analysed (DFF bound to a TXD chain)",
                         FormatCount(usage.bindings.size())});
    AppendTableRow(out, {"Texture references (distinct per model)", FormatCount(usage.references)});
    AppendTableRow(out, {"Resolved to a TXD texture", FormatCount(usage.resolved) + " (" +
                                                          FormatPercent(usage.resolved,
                                                                        usage.references) +
                                                          ")"});
    AppendTableRow(out, {"Unresolved references", FormatCount(usage.unresolved.size())});
    AppendTableRow(out, {"Unique referenced textures",
                         FormatCount(usage.unique.textures) + "; " + SizePair(usage.unique)});
    AppendTableRow(out, {"Same textures embedded per model",
                         FormatCount(usage.embedded.textures) + " copies; RGBA " +
                             FormatMebibytes(usage.embedded.rgba) + " (" +
                             FormatRatio(usage.embedded.rgba, usage.unique.rgba) + "), stored " +
                             FormatMebibytes(usage.embedded.stored) + " (" +
                             FormatRatio(usage.embedded.stored, usage.unique.stored) + ")"});
    AppendTableRow(out, {"Textures referenced by no model",
                         FormatCount(usage.unused.textures) + "; " + SizePair(usage.unused)});
    AppendTableRow(out, {"TXDs with no models", FormatCount(usage.txdsWithoutModels.size())});
    out += "\n";
}

void AppendSharing(std::string& out, const UsageReport& usage) {
    out += "## Texture sharing\n\n";
    out += "Models per referenced texture, after resolving each material texture name "
           "through the model TXD and its parents.\n\n";
    AppendTableHeader(out, {{"Models per texture"}, {"Textures", Align::Right},
                            {"Share", Align::Right}});
    for (size_t bucket = 0; bucket < kUsageBucketCount; ++bucket) {
        AppendTableRow(out, {UsageBucketLabel(bucket), FormatCount(usage.distribution[bucket]),
                             FormatPercent(usage.distribution[bucket], usage.unique.textures)});
    }
    out += "\n### Most shared textures\n\n";
    std::vector<const TextureUse*> sorted;
    for (const TextureUse& use : usage.textures) {
        sorted.push_back(&use);
    }
    std::stable_sort(sorted.begin(), sorted.end(), [](const TextureUse* a, const TextureUse* b) {
        return a->models > b->models;
    });
    sorted.resize(std::min(sorted.size(), kTopTextures));
    AppendTableHeader(out, {{"TXD"}, {"Texture"}, {"Size"}, {"Format"}, {"Models", Align::Right}});
    for (const TextureUse* use : sorted) {
        const std::string size =
            std::to_string(use->texture->width) + "x" + std::to_string(use->texture->height);
        AppendTableRow(out, {use->txd->name, use->texture->name, size,
                             DescribeTextureFormat(*use->texture), FormatCount(use->models)});
    }
    out += "\n";
}

void AppendUnusedAndUnresolved(std::string& out, const UsageReport& usage) {
    out += "## Unresolved and unreferenced\n\n";
    std::map<std::string, size_t> byReason;
    std::map<std::string, size_t> byTexture;
    for (const UnresolvedReference& reference : usage.unresolved) {
        ++byReason[UnresolvedReasonText(reference.reason)];
        ++byTexture[ToLowerAscii(reference.texture)];
    }
    AppendTableHeader(out, {{"Unresolved reason"}, {"References", Align::Right}});
    for (const auto& [reason, count] : TopEntries(byReason, kTopGroups)) {
        AppendTableRow(out, {reason, FormatCount(count)});
    }
    out += "\nMost frequent unresolved names: ";
    std::string names;
    for (const auto& [name, count] : TopEntries(byTexture, kTopGroups)) {
        names += (names.empty() ? "" : ", ") + Code(name) + " " + FormatCount(count);
    }
    out += (names.empty() ? "none" : names) + ".\n\n";

    std::map<std::string, size_t> unusedBySource;
    for (const TextureUse& use : usage.textures) {
        unusedBySource[use.txd->source] += use.models == 0 ? 1 : 0;
    }
    std::map<std::string, size_t> emptyTxdsBySource;
    for (const TxdRecord* txd : usage.txdsWithoutModels) {
        ++emptyTxdsBySource[txd->source];
    }
    AppendTableHeader(out, {{"TXD source"}, {"Unreferenced textures", Align::Right},
                            {"TXDs with no models", Align::Right}});
    for (const auto& [source, count] : unusedBySource) {
        const auto empty = emptyTxdsBySource.find(source);
        AppendTableRow(out, {source, FormatCount(count),
                             FormatCount(empty != emptyTxdsBySource.end() ? empty->second : 0)});
    }
    out += "\n";
}

void AppendGroupedFailures(std::string& out, const char* title,
                           const std::map<std::string, size_t>& counts,
                           const std::map<std::string, std::string>& examples) {
    out += "### " + std::string(title) + "\n\n";
    if (counts.empty()) {
        out += "None.\n\n";
        return;
    }
    AppendTableHeader(out, {{"Error"}, {"Count", Align::Right}, {"Example"}});
    for (const auto& [error, count] : TopEntries(counts, kTopGroups)) {
        AppendTableRow(out, {error, FormatCount(count), examples.at(error)});
    }
    out += "\n";
}

void AppendLibrw(std::string& out, const Inventory& inventory) {
    out += "## librw\n\n";
    std::map<std::string, size_t> dffErrors;
    std::map<std::string, size_t> txdErrors;
    std::map<std::string, size_t> decodeErrors;
    std::map<std::string, size_t> messages;
    std::map<std::string, std::string> examples;
    for (const DffRecord& dff : inventory.dffs) {
        const std::string example = dff.source + "/" + dff.name + ".dff";
        if (!dff.librw.ok) {
            ++dffErrors[dff.librw.error];
            examples.emplace(dff.librw.error, example);
            continue;
        }
        for (const std::string& message : dff.librw.messages) {
            ++messages[message];
            examples.emplace(message, example);
        }
    }
    for (const TxdRecord& txd : inventory.txds) {
        const std::string example = txd.source + "/" + txd.name + ".txd";
        if (!txd.librw.ok) {
            ++txdErrors[txd.librw.error];
            examples.emplace(txd.librw.error, example);
        }
        for (const NativeTexture& texture : txd.textures) {
            for (const LibrwTextureDecode& decode : txd.librw.textures) {
                if (!decode.ok && ToLowerAscii(decode.name) == ToLowerAscii(texture.name)) {
                    const std::string key = DescribeTextureFormat(texture) + ": " + decode.error;
                    ++decodeErrors[key];
                    examples.emplace(key, example + " " + texture.name);
                }
            }
        }
    }
    AppendGroupedFailures(out, "DFF load failures", dffErrors, examples);
    AppendGroupedFailures(out, "TXD load failures", txdErrors, examples);
    AppendGroupedFailures(out, "Texture decode failures (by format)", decodeErrors, examples);
    AppendGroupedFailures(out, "Messages printed during successful DFF loads", messages, examples);
}

void AppendMethod(std::string& out) {
    out += "## Method\n\n";
    out += "- Chunks are walked without librw; a chunk is descended into only when its type is "
           "a known container, and Extension children are counted as plugins of the owning "
           "object.\n";
    out += "- Material textures include Material Effects textures and Specular Material "
           "names. A model's references are deduplicated by lower-case name.\n";
    out += "- Models come from the IDE files of `data/default.dat` and `data/gta.dat`; the "
           "first definition of a model name is used. Parents come from `txdp` sections, and "
           "every `cars` TXD gets the `vehicle` parent as the game assigns it.\n";
    out += "- DFFs without an IDE entry use the TXD of the same name when one exists.\n";
    out += "- When a name exists in several archives, the first in gta3.img, gta_int.img, "
           "player.img, cutscene.img, loose files order is used.\n";
    out += "- RGBA size is width x height x 4 of the base level. Stored size is the whole "
           "Texture Native chunk, header and mipmaps included.\n";
    out += "- librw loads every Clump of each DFF; the chunk walk covers every top-level "
           "chunk. The GTA data parsers read the DFF object layout themselves and never call "
           "librw.\n";
    out += "- Palettized Direct3D rasters are expanded to RGBA by the tool, because librw's "
           "`d3d::rasterToImage` converts their palette indices as colours and writes past "
           "the image buffer.\n";
    out += "- COL files come from gta3.img, gta_int.img and models/coll; IFP files from "
           "anim/ped.ifp, anim.img and cuts.img.\n";
    out += "- models/coll/peds.col is read by the game only for its version stamp (every "
           "100th byte from offset 100, minus 23). The entries the stamp overwrites are "
           "counted, not parsed, and entries whose name field is one byte short are parsed "
           "from byte 31.\n";
    out += "- A Collision Model plugin that does not start with a COL FourCC is parsed as a "
           "COLL body without the entry header.\n";
    out += "- In a UV animation the opening key frames at time 0, one per animated node, "
           "have no predecessor; their previous-frame field is not checked.\n";
    out += "- Clothes clumps are compared with the clump whose atomic is named `normal`. "
           "Hashes cover triangles with material indices, the first texture coordinate set, "
           "skin indices and weights, and positions; the order-free variants compare "
           "vertices by texture coordinates and skin data.\n";
}

}

std::string BuildMarkdownReport(const Inventory& inventory, const IdeCatalog& catalog,
                                const UsageReport& usage) {
    const ReportSummary summary = SummarizeInventory(inventory);
    std::string out = "# Vanilla Asset Inspection\n\n";
    AppendKeyNumbers(out, summary, usage, inventory.formats);
    AppendSharing(out, usage);
    AppendUnusedAndUnresolved(out, usage);
    AppendLibrw(out, inventory);
    AppendParserSections(out, inventory.formats);
    AppendPluginTables(out, inventory);
    AppendChunkTables(out, inventory);
    AppendSourceTables(out, inventory, catalog);
    out += "\n";
    AppendMethod(out);
    return out;
}
