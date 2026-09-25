#include "converter/report_json.h"

#include "converter/json_writer.h"
#include "converter/report_json_files.h"
#include "converter/report_parsers.h"
#include "converter/report_summary.h"
#include "converter/rw_ids.h"

namespace {

void WriteSizeTotals(JsonWriter& json, std::string_view key, const SizeTotals& totals) {
    json.BeginObjectField(key);
    json.UIntField("textures", totals.textures);
    json.UIntField("rgbaBytes", totals.rgba);
    json.UIntField("storedBytes", totals.stored);
    json.EndObject();
}

void WriteLoadTotals(JsonWriter& json, std::string_view key, const LoadTotals& totals) {
    json.BeginObjectField(key);
    json.UIntField("files", totals.files);
    json.BeginObjectField("filesBySource");
    for (const auto& [source, count] : totals.filesBySource) {
        json.UIntField(source, count);
    }
    json.EndObject();
    json.UIntField("chunkWalkErrors", totals.scanErrors);
    json.UIntField("librwLoaded", totals.librwLoaded);
    json.UIntField("librwFailed", totals.librwFailed);
    json.UIntField("librwLoadedWithMessages", totals.librwWithMessages);
    json.EndObject();
}

void WriteSummary(JsonWriter& json, const Inventory& inventory, const UsageReport& usage) {
    const ReportSummary summary = SummarizeInventory(inventory);
    json.BeginObjectField("summary");
    WriteLoadTotals(json, "dff", summary.dff);
    WriteLoadTotals(json, "txd", summary.txd);
    json.UIntField("nativeTextures", summary.nativeTextures);
    json.UIntField("texturesDecoded", summary.texturesDecoded);
    json.UIntField("texturesDecodeFailed", summary.texturesDecodeFailed);
    json.UIntField("texturesPaletteExpanded", summary.texturesPaletteExpanded);
    json.UIntField("materialTextureReferences", summary.materialReferences);
    json.UIntField("modelTextureReferences", usage.references);
    json.UIntField("resolvedReferences", usage.resolved);
    json.UIntField("unresolvedReferences", usage.unresolved.size());
    WriteSizeTotals(json, "uniqueReferenced", usage.unique);
    WriteSizeTotals(json, "embeddedPerModel", usage.embedded);
    WriteSizeTotals(json, "unreferenced", usage.unused);
    json.UIntField("txdsWithoutModels", usage.txdsWithoutModels.size());
    json.UIntField("readErrors", inventory.readErrors.size());
    json.EndObject();
}

void WriteArchives(JsonWriter& json, const Inventory& inventory) {
    json.BeginArrayField("archives");
    for (const ArchiveSummary& archive : inventory.archives) {
        json.BeginObject();
        json.StringField("name", archive.name);
        json.BoolField("found", archive.found);
        json.StringField("error", archive.error);
        json.UIntField("entries", archive.entries);
        json.BeginObjectField("byExtension");
        for (const auto& [extension, count] : archive.byExtension) {
            json.UIntField(extension, count);
        }
        json.EndObject();
        json.EndObject();
    }
    json.EndArray();
    json.BeginArrayField("readErrors");
    for (const std::string& error : inventory.readErrors) {
        json.String(error);
    }
    json.EndArray();
}

void WriteIde(JsonWriter& json, const IdeCatalog& catalog) {
    json.BeginObjectField("ide");
    json.BeginArrayField("files");
    for (const std::string& file : catalog.files) {
        json.String(file);
    }
    json.EndArray();
    json.BeginArrayField("missingFiles");
    for (const std::string& file : catalog.missingFiles) {
        json.String(file);
    }
    json.EndArray();
    json.UIntField("modelLines", catalog.models.size());
    json.BeginObjectField("modelLinesBySection");
    for (const auto& [section, count] : catalog.modelsBySection) {
        json.UIntField(section, count);
    }
    json.EndObject();
    json.UIntField("txdpLines", catalog.explicitParents);
    json.UIntField("vehicleParentLinks", catalog.vehicleParents);
    json.BeginObjectField("txdParents");
    for (const auto& [child, parent] : catalog.txdParents) {
        json.StringField(child, parent);
    }
    json.EndObject();
    json.EndObject();
}

void WriteChunkPairs(JsonWriter& json, std::string_view key, const ChunkCounters& counters) {
    json.BeginArrayField(key);
    for (const auto& [pair, count] : counters.byParent) {
        json.BeginObject();
        json.StringField("parent",
                         pair.first == kNoParent ? "(top level)" : ChunkLabel(pair.first));
        json.StringField("chunk", ChunkLabel(pair.second));
        json.UIntField("count", count);
        json.EndObject();
    }
    json.EndArray();
}

void WriteCounters(JsonWriter& json, std::string_view key, const ChunkCounters& counters,
                   const Inventory& inventory) {
    json.BeginObjectField(key);
    json.BeginArrayField("byType");
    for (const auto& [type, count] : counters.byType) {
        json.BeginObject();
        json.StringField("id", FormatChunkId(type));
        json.StringField("name", ChunkName(type) != nullptr ? ChunkName(type) : "");
        json.UIntField("count", count);
        json.EndObject();
    }
    json.EndArray();
    WriteChunkPairs(json, "byParent", counters);
    json.BeginArrayField("plugins");
    for (const auto& [pair, count] : counters.plugins) {
        json.BeginObject();
        json.StringField("owner", ChunkLabel(pair.first));
        json.StringField("id", FormatChunkId(pair.second));
        json.StringField("name", ChunkName(pair.second) != nullptr ? ChunkName(pair.second) : "");
        json.UIntField("occurrences", count);
        json.UIntField("files", counters.pluginFiles.at(pair));
        json.StringField("librw", PluginSupportName(inventory.pluginSupport.at(pair)));
        json.EndObject();
    }
    json.EndArray();
    json.BeginArrayField("versions");
    for (const auto& [version, count] : counters.versions) {
        json.BeginObject();
        json.StringField("version", FormatLibraryVersion(version));
        json.UIntField("chunks", count);
        json.EndObject();
    }
    json.EndArray();
    json.EndObject();
}

}

std::string BuildJsonReport(const Inventory& inventory, const IdeCatalog& catalog,
                            const UsageReport& usage) {
    JsonWriter json;
    json.BeginObject();
    WriteSummary(json, inventory, usage);
    WriteArchives(json, inventory);
    WriteIde(json, catalog);
    json.BeginObjectField("chunks");
    WriteCounters(json, "dff", inventory.dffChunks, inventory);
    WriteCounters(json, "txd", inventory.txdChunks, inventory);
    json.EndObject();
    WriteTextureUsageJson(json, usage);
    WriteParsersJson(json, inventory.formats);
    WriteDffFilesJson(json, inventory);
    WriteTxdFilesJson(json, inventory);
    json.EndObject();
    return json.Text();
}
