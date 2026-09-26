#include "converter/convert/data_converter.h"

#include "converter/ascii_text.h"
#include "converter/convert/level_file.h"
#include "converter/file_io.h"
#include "converter/img_archive.h"
#include "converter/json_writer.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

constexpr const char* kLevelFile = "data/gta.dat";
constexpr const char* kLevelOutput = "maps/gta.dat";
constexpr const char* kManifestOutput = "maps/streaming.json";
constexpr const char* kStreamedDirectory = "maps/streamed";
constexpr std::string_view kStreamSuffix = "_stream";
constexpr std::string_view kNodesPrefix = "nodes";
constexpr uint64_t kManifestVersion = 1;

// CStreaming::InitImageList registers these two archives before the IMG
// lines of gta.dat, so their entries come first in the streaming order.
constexpr const char* kModelArchives[] = {"models/gta3.img", "models/gta_int.img"};

// What CStreaming::LoadCdDirectory registers an IMG entry as.
enum class Resource { None, StreamedIpl, Nodes, Collision, Recording, Script, Count };

enum class ArchiveRole { Models, Recordings, Scripts };

struct ArchiveSource {
    std::filesystem::path path;
    std::string label;
    ArchiveRole role = ArchiveRole::Models;
};

struct DataOutput {
    std::filesystem::path outDir;
    // Lower-case logical paths already written. The first entry of a name
    // wins, as in the game's streaming directory.
    std::set<std::string> written;
    std::vector<std::string> resources;
    std::vector<std::string> notes;
    std::array<size_t, static_cast<size_t>(Resource::Count)> counts{};
    size_t textIpls = 0;
    size_t unmatchedIpls = 0;
    int failures = 0;
};

void ReportError(DataOutput& output, const std::string& message) {
    std::printf("error: %s\n", message.c_str());
    ++output.failures;
}

bool WriteOutput(DataOutput& output, const std::string& logical, const void* data, size_t size) {
    const std::filesystem::path target = output.outDir / std::filesystem::u8path(logical);
    std::error_code code;
    std::filesystem::create_directories(target.parent_path(), code);
    if (code) {
        ReportError(output, "cannot create " + PathToUtf8(target.parent_path()) + ": " +
                                code.message());
        return false;
    }
    std::string error;
    if (!WriteFileBytes(target, data, size, error)) {
        ReportError(output, error);
        return false;
    }
    return true;
}

bool ConvertLevelFile(const std::filesystem::path& gameDir, convert::LevelPlan& plan,
                      DataOutput& output) {
    std::vector<uint8_t> bytes;
    std::string error;
    if (!ReadFileBytes(gameDir / std::filesystem::u8path(kLevelFile), bytes, error)) {
        ReportError(output, error);
        return false;
    }
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    convert::PlanLevelFile(text, plan, output.notes);
    return WriteOutput(output, kLevelOutput, plan.text.data(), plan.text.size());
}

void CopyTextIpls(const std::filesystem::path& gameDir, const std::vector<convert::TextIpl>& ipls,
                  DataOutput& output) {
    std::vector<uint8_t> bytes;
    std::string error;
    for (const convert::TextIpl& ipl : ipls) {
        if (!output.written.insert(ToLowerAscii(ipl.logicalPath)).second) {
            output.notes.push_back("gta.dat names " + ipl.logicalPath + " more than once");
            continue;
        }
        if (!ReadFileBytes(gameDir / std::filesystem::u8path(ipl.vanillaPath), bytes, error)) {
            ReportError(output, error);
            continue;
        }
        if (WriteOutput(output, ipl.logicalPath, bytes.data(), bytes.size())) {
            ++output.textIpls;
        }
    }
}

// Directory of every text IPL by lower-case file stem. The game relates a
// binary IPL named <stem>_stream<N> to the text IPL of that stem
// (CIplStore::SetupRelatedIpls), so the binary file is placed next to it.
std::map<std::string, std::string> TextIplDirectories(const std::vector<convert::TextIpl>& ipls) {
    std::map<std::string, std::string> directories;
    for (const convert::TextIpl& ipl : ipls) {
        const size_t slash = ipl.logicalPath.rfind('/');
        std::string stem;
        std::string extension;
        SplitFileName(std::string_view(ipl.logicalPath).substr(slash + 1), stem, extension);
        directories.emplace(stem, ipl.logicalPath.substr(0, slash));
    }
    return directories;
}

std::string PlaceStreamedIpl(const ArchiveSource& source, const std::string& name,
                             const std::string& stem,
                             const std::map<std::string, std::string>& directories,
                             DataOutput& output) {
    const size_t suffix = stem.rfind(kStreamSuffix);
    const auto found =
        suffix == std::string::npos ? directories.end() : directories.find(stem.substr(0, suffix));
    if (found != directories.end()) {
        return found->second + "/" + name;
    }
    output.notes.push_back(source.label + ": " + name + " matches no text IPL; placed in " +
                           kStreamedDirectory);
    ++output.unmatchedIpls;
    return std::string(kStreamedDirectory) + "/" + name;
}

// Returns the kind the game registers the entry as and its logical path, or
// Resource::None for entries other converters handle or the game ignores.
Resource PlaceEntry(const ArchiveSource& source, const std::string& name,
                    const std::map<std::string, std::string>& directories, DataOutput& output,
                    std::string& logical) {
    std::string stem;
    std::string extension;
    SplitFileName(name, stem, extension);
    if (source.role == ArchiveRole::Models) {
        if (extension == "ipl") {
            logical = PlaceStreamedIpl(source, name, stem, directories, output);
            return Resource::StreamedIpl;
        }
        // Map collision streams per COL archive through CColStore; the files
        // are copied whole until the object converter compiles them from glbs.
        if (extension == "col") {
            logical = "collision/" + name;
            return Resource::Collision;
        }
        // Models, textures and animations belong to other commands.
        if (extension != "dat") {
            return Resource::None;
        }
        if (stem.compare(0, kNodesPrefix.size(), kNodesPrefix) == 0) {
            logical = "paths/" + name;
            return Resource::Nodes;
        }
    } else if (source.role == ArchiveRole::Recordings && extension == "rrr") {
        logical = "recordings/" + name;
        return Resource::Recording;
    } else if (source.role == ArchiveRole::Scripts && extension == "scm") {
        logical = "scripts/" + name;
        return Resource::Script;
    }
    output.notes.push_back(source.label + ": skipped " + name +
                           ", which the game does not stream from this archive");
    return Resource::None;
}

void ConvertArchive(const ArchiveSource& source,
                    const std::map<std::string, std::string>& directories, DataOutput& output) {
    ImgArchive archive;
    std::string error;
    if (!archive.Open(source.path, error)) {
        ReportError(output, source.label + ": " + error);
        return;
    }
    std::vector<uint8_t> bytes;
    for (const ImgEntry& entry : archive.Entries()) {
        std::string logical;
        const Resource kind = PlaceEntry(source, entry.name, directories, output, logical);
        if (kind == Resource::None) {
            continue;
        }
        if (entry.name.find('/') != std::string::npos || !convert::IsLogicalPath(logical)) {
            output.notes.push_back(source.label + ": skipped " + entry.name +
                                   ", whose name is not a valid logical path");
            continue;
        }
        if (!output.written.insert(ToLowerAscii(logical)).second) {
            output.notes.push_back(source.label + ": skipped duplicate " + entry.name +
                                   "; the first entry of a name wins");
            continue;
        }
        if (!archive.ReadEntry(entry, bytes, error)) {
            ReportError(output, source.label + ": " + error);
            continue;
        }
        if (WriteOutput(output, logical, bytes.data(), bytes.size())) {
            output.resources.push_back(logical);
            ++output.counts[static_cast<size_t>(kind)];
        }
    }
}

std::string ConvertModelArchives(const std::filesystem::path& gameDir,
                                 const std::map<std::string, std::string>& directories,
                                 DataOutput& output) {
    std::string sources;
    size_t& ipls = output.counts[static_cast<size_t>(Resource::StreamedIpl)];
    for (const char* archive : kModelArchives) {
        const size_t before = ipls;
        ConvertArchive({gameDir / std::filesystem::u8path(archive), archive, ArchiveRole::Models},
                       directories, output);
        sources += (sources.empty() ? "" : ", ") + std::to_string(ipls - before) + " from " +
                   archive;
    }
    return sources;
}

void ConvertDataArchives(const std::filesystem::path& gameDir,
                         const std::vector<convert::DataImg>& archives,
                         const std::map<std::string, std::string>& directories,
                         DataOutput& output) {
    bool recordings = false;
    bool scripts = false;
    for (const convert::DataImg& archive : archives) {
        const bool isRecordings = archive.kind == convert::DataArchive::Recordings;
        recordings = recordings || isRecordings;
        scripts = scripts || !isRecordings;
        ConvertArchive({gameDir / std::filesystem::u8path(archive.vanillaPath), archive.vanillaPath,
                        isRecordings ? ArchiveRole::Recordings : ArchiveRole::Scripts},
                       directories, output);
    }
    if (!recordings) {
        output.notes.push_back("gta.dat has no IMG line for DATA\\PATHS\\CARREC.IMG");
    }
    if (!scripts) {
        output.notes.push_back("gta.dat has no IMG line for DATA\\SCRIPT\\SCRIPT.IMG");
    }
}

void WriteManifest(DataOutput& output) {
    JsonWriter json;
    json.BeginObject();
    json.UIntField("formatVersion", kManifestVersion);
    json.BeginArrayField("resources");
    for (const std::string& resource : output.resources) {
        json.String(resource);
    }
    json.EndArray();
    json.EndObject();
    WriteOutput(output, kManifestOutput, json.Text().data(), json.Text().size());
}

void PrintSummary(const convert::LevelPlan& plan, const std::string& iplSources,
                  const DataOutput& output) {
    const auto count = [&output](Resource kind) {
        return output.counts[static_cast<size_t>(kind)];
    };
    std::printf("maps: %zu text IPL file(s)\n", output.textIpls);
    std::printf("%s: %zu line(s), %zu IPL path(s) rewritten, %zu IMG line(s) dropped\n",
                kLevelOutput, plan.lineCount, plan.rewrittenLines, plan.droppedLines);
    std::printf("maps: %zu binary IPL(s) (%s), %zu in %s\n", count(Resource::StreamedIpl),
                iplSources.c_str(), output.unmatchedIpls, kStreamedDirectory);
    std::printf("paths: %zu node file(s)\n", count(Resource::Nodes));
    std::printf("collision: %zu file(s)\n", count(Resource::Collision));
    std::printf("recordings: %zu file(s)\n", count(Resource::Recording));
    std::printf("scripts: %zu file(s)\n", count(Resource::Script));
    std::printf("%s: %zu resource(s)\n", kManifestOutput, output.resources.size());
    for (const std::string& note : output.notes) {
        std::printf("  note: %s\n", note.c_str());
    }
}

}

int RunConvertData(const std::filesystem::path& gameDir, const std::filesystem::path& outDir) {
    DataOutput output;
    output.outDir = outDir;
    output.written = {kLevelOutput, kManifestOutput};
    convert::LevelPlan plan;
    if (!ConvertLevelFile(gameDir, plan, output)) {
        return 1;
    }
    CopyTextIpls(gameDir, plan.ipls, output);
    const std::map<std::string, std::string> directories = TextIplDirectories(plan.ipls);
    const std::string iplSources = ConvertModelArchives(gameDir, directories, output);
    ConvertDataArchives(gameDir, plan.archives, directories, output);
    WriteManifest(output);
    PrintSummary(plan, iplSources, output);
    return output.failures == 0 ? 0 : 1;
}
