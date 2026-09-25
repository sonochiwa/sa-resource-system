#include "converter/asset_inventory.h"

#include "converter/ascii_text.h"
#include "converter/collision_validation.h"
#include "converter/dff_validation.h"
#include "converter/file_io.h"
#include "converter/ifp_validation.h"
#include "converter/img_archive.h"

#include <algorithm>
#include <cstdio>
#include <system_error>
#include <utility>

namespace {

// Streaming archives in the order their names take priority in this report.
constexpr const char* kImgArchives[] = {"models/gta3.img", "models/gta_int.img",
                                        "models/player.img", "models/cutscene.img",
                                        "anim/anim.img",     "anim/cuts.img"};
constexpr const char* kLooseRoots[] = {"models", "anim"};
constexpr size_t kProgressInterval = 2000;

struct BuildContext {
    Inventory& inventory;
    LibrwSession& session;
    size_t processed = 0;
};

void ProcessDff(BuildContext& context, const std::string& source, const std::string& stem,
                std::vector<uint8_t>& bytes) {
    ScanResult scan = ScanRwFile(bytes);
    MergeCounters(context.inventory.dffChunks, scan.counters);
    DffRecord record;
    record.source = source;
    record.name = stem;
    record.bytes = bytes.size();
    record.version = scan.rootVersion;
    record.rootTypes = std::move(scan.rootTypes);
    record.scanError = scan.ok ? std::string() : scan.error;
    record.textureRefs = std::move(scan.textureRefs);
    record.librw = context.session.LoadClump(bytes);
    CheckDff(context.inventory.formats, source + "/" + stem + ".dff",
             {bytes.data(), bytes.size()}, record.librw);
    context.inventory.dffs.push_back(std::move(record));
}

void ProcessTxd(BuildContext& context, const std::string& source, const std::string& stem,
                std::vector<uint8_t>& bytes) {
    ScanResult scan = ScanRwFile(bytes);
    MergeCounters(context.inventory.txdChunks, scan.counters);
    TxdRecord record;
    record.source = source;
    record.name = stem;
    record.bytes = bytes.size();
    record.version = scan.rootVersion;
    record.scanError = scan.ok ? std::string() : scan.error;
    record.textures = std::move(scan.nativeTextures);
    record.librw = context.session.LoadTexDictionary(bytes);
    context.inventory.txds.push_back(std::move(record));
}

bool IsInspected(const std::string& extension) {
    return extension == "dff" || extension == "txd" || extension == "col" || extension == "ifp";
}

void ProcessFile(BuildContext& context, const std::string& source, const std::string& stem,
                 const std::string& extension, std::vector<uint8_t>& bytes) {
    const std::string file = source + "/" + stem + "." + extension;
    if (extension == "dff") {
        ProcessDff(context, source, stem, bytes);
    } else if (extension == "txd") {
        ProcessTxd(context, source, stem, bytes);
    } else if (extension == "col") {
        CheckColFile(context.inventory.formats, file, {bytes.data(), bytes.size()});
    } else {
        CheckIfpFile(context.inventory.formats, file, {bytes.data(), bytes.size()});
    }
    ++context.processed;
    if (context.processed % kProgressInterval == 0) {
        std::printf("  %zu files processed\n", context.processed);
    }
}

void ScanImgArchive(BuildContext& context, const std::filesystem::path& gameDir,
                    const char* relative) {
    const std::filesystem::path path = gameDir / std::filesystem::u8path(relative);
    ArchiveSummary summary;
    summary.name = PathToUtf8(path.filename());
    ImgArchive archive;
    if (!archive.Open(path, summary.error)) {
        std::printf("%s: %s\n", summary.name.c_str(), summary.error.c_str());
        context.inventory.archives.push_back(std::move(summary));
        return;
    }
    summary.found = true;
    summary.entries = archive.Entries().size();
    std::printf("%s: %zu entries\n", summary.name.c_str(), summary.entries);
    std::vector<uint8_t> bytes;
    for (const ImgEntry& entry : archive.Entries()) {
        std::string stem;
        std::string extension;
        SplitFileName(entry.name, stem, extension);
        ++summary.byExtension[extension];
        if (!IsInspected(extension)) {
            continue;
        }
        std::string error;
        if (!archive.ReadEntry(entry, bytes, error)) {
            context.inventory.readErrors.push_back(summary.name + ": " + error);
            continue;
        }
        ProcessFile(context, summary.name, stem, extension, bytes);
    }
    context.inventory.archives.push_back(std::move(summary));
}

void ScanLooseFiles(BuildContext& context, const std::filesystem::path& gameDir,
                    const char* relative) {
    const std::filesystem::path root = gameDir / relative;
    ArchiveSummary summary;
    summary.name = std::string(relative) + " (loose files)";
    std::vector<std::filesystem::path> files;
    std::error_code code;
    for (std::filesystem::recursive_directory_iterator it(root, code), end; !code && it != end;
         it.increment(code)) {
        if (it->is_regular_file(code)) {
            files.push_back(it->path());
        }
    }
    if (code) {
        summary.error = code.message();
    }
    summary.found = !files.empty();
    std::sort(files.begin(), files.end());
    std::vector<uint8_t> bytes;
    for (const std::filesystem::path& file : files) {
        std::string stem;
        std::string extension;
        SplitFileName(PathToUtf8(file.filename()), stem, extension);
        if (extension == "img") {
            continue;
        }
        ++summary.entries;
        ++summary.byExtension[extension];
        if (!IsInspected(extension)) {
            continue;
        }
        std::string error;
        if (!ReadFileBytes(file, bytes, error)) {
            context.inventory.readErrors.push_back(error);
            continue;
        }
        const std::string source =
            ToLowerAscii(file.parent_path().lexically_relative(gameDir).generic_u8string());
        ProcessFile(context, source, stem, extension, bytes);
    }
    std::printf("%s: %zu files\n", summary.name.c_str(), summary.entries);
    context.inventory.archives.push_back(std::move(summary));
}

void QueryPluginSupport(Inventory& inventory, const LibrwSession& session) {
    for (const ChunkCounters* counters : {&inventory.dffChunks, &inventory.txdChunks}) {
        for (const auto& entry : counters->plugins) {
            inventory.pluginSupport[entry.first] =
                session.QueryPlugin(entry.first.first, entry.first.second);
        }
    }
}

}

bool BuildInventory(const std::filesystem::path& gameDir, Inventory& inventory,
                    std::string& error) {
    LibrwSession session;
    if (!session.Start(error)) {
        return false;
    }
    BuildContext context{inventory, session};
    for (const char* archive : kImgArchives) {
        ScanImgArchive(context, gameDir, archive);
    }
    for (const char* root : kLooseRoots) {
        ScanLooseFiles(context, gameDir, root);
    }
    QueryPluginSupport(inventory, session);
    return true;
}
