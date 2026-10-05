#include "converter/validate/validation.h"

#include "converter/convert/clothes_catalog.h"
#include "converter/validate/asset_checks.h"
#include "converter/validate/cutscene_checks.h"
#include "converter/validate/texture_checks.h"
#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "game/texture_types.h"
#include "registry/asset_registry.h"
#include "registry/id_table.h"
#include "ui/texture_sets.h"
#include "vfs/file_index.h"
#include "vfs/index_cache.h"
#include "vfs/logical_path.h"

#include <map>
#include <mutex>

namespace validate {
namespace {

constexpr char kErrorPrefix[] = "error: ";
constexpr char kWarningPrefix[] = "warning: ";

// Lines the loader's code logs while an asset is checked.
std::mutex g_linesMutex;
std::vector<std::string> g_lines;

void CollectLine(const char* line) {
    std::lock_guard<std::mutex> lock(g_linesMutex);
    g_lines.push_back(line);
}

void DrainLoaderLog(Report& report) {
    std::lock_guard<std::mutex> lock(g_linesMutex);
    for (const std::string& line : g_lines) {
        report.Warning("loader", line);
    }
    g_lines.clear();
}

struct Note {
    Severity severity = Severity::kInfo;
    std::string text;
};

Note ParseNote(const std::string& line) {
    if (line.compare(0, sizeof(kErrorPrefix) - 1, kErrorPrefix) == 0) {
        return {Severity::kError, line.substr(sizeof(kErrorPrefix) - 1)};
    }
    if (line.compare(0, sizeof(kWarningPrefix) - 1, kWarningPrefix) == 0) {
        return {Severity::kWarning, line.substr(sizeof(kWarningPrefix) - 1)};
    }
    return {Severity::kInfo, line};
}

// Registry notes read "<path> (<layer>): <message>" or "<path> (<layer>)
// <message>". Without base content, the handling.cfg lines and basedOn
// targets cannot be known, so the notes that name them only inform.
void AddRegistryNote(const ValidationInput& input, const std::string& line, Report& report) {
    Note note = ParseNote(line);
    const size_t open = note.text.find(" (");
    const size_t close = open == std::string::npos ? open : note.text.find(')', open);
    if (close == std::string::npos) {
        return;
    }
    const std::string path = note.text.substr(0, open);
    const std::string layer = note.text.substr(open + 2, close - open - 2);
    bool target = false;
    for (uint32_t index : input.targets) {
        target = target || input.layers[index].name == layer;
    }
    const bool selected =
        input.assetPath.empty() || vfs::PathKey(path) == vfs::PathKey(input.assetPath);
    if (!target || !selected) {
        return;
    }
    std::string message = note.text.substr(close + 1);
    message.erase(0, message.find_first_not_of(": "));
    const bool needsBase = message.find("handling.cfg") != std::string::npos ||
                           message.find("basedOn") != std::string::npos;
    if (!input.hasBase && needsBase) {
        note.severity = Severity::kInfo;
        message += " (no base content given: pass --game)";
    }
    report.SetAsset(input.targets.size() > 1 ? path + " (" + layer + ")" : path);
    report.Add(note.severity, "registry", message);
}

// Notes of the layer scan and the load order that concern the checked layers.
void AddInputNotes(const ValidationInput& input, const std::vector<std::string>& notes,
                   Report& report) {
    report.SetAsset("");
    for (const std::string& line : notes) {
        const Note note = ParseNote(line);
        bool relevant = note.severity != Severity::kInfo;
        for (uint32_t index : input.targets) {
            relevant = relevant || note.text.find(input.layers[index].name) != std::string::npos;
        }
        if (relevant) {
            report.Add(note.severity, "", note.text);
        }
    }
}

bool Selected(const ValidationInput& input, const vfs::AssetEntry& entry) {
    return input.assetPath.empty() || vfs::PathKey(entry.path) == vfs::PathKey(input.assetPath);
}

void RunRegistry(const ValidationInput& input, vfs::FileIndex& index, Report& report) {
    registry::IdTable ids;
    std::vector<std::string> notes;
    if (!input.idsFile.empty()) {
        ids.Load(input.idsFile, notes);
    }
    vfs::IndexCache cache;
    registry::AssetRegistry registry;
    registry.Build(index, cache, ids, notes);
    for (const std::string& line : notes) {
        AddRegistryNote(input, line, report);
    }
}

// Two visible texture folders that stand for one dictionary: the game uses
// the first in path order (ui/texture_sets.cpp).
void CheckTextureSetDictionaries(const ValidationInput& input, const vfs::FileIndex& index,
                                 Report& report) {
    std::map<std::string, std::string> owners;
    for (const vfs::AssetEntry& entry : index.Assets()) {
        ui::TextureSet set;
        std::string error;
        const vfs::AssetSource& source = entry.sources.front();
        if (!entry.IsDirectory() || !ui::IsTextureSetLocation(entry.path) ||
            !ui::ReadTextureSet(source.directory, entry.path, set, error)) {
            continue;
        }
        const auto [found, inserted] = owners.emplace(set.legacyKey, entry.path);
        if (!inserted && input.IsTarget(source.layer)) {
            report.SetAsset(entry.path);
            report.Warning("asset.json", "legacyTxd " + set.legacyKey + " is also the "
                                         "dictionary of " + found->second + "; the game uses "
                                         "only one of them",
                           "replace " + found->second + " at its own path instead");
        }
    }
}

// Clothes texture folders have no manifest: the clothes index takes
// clothes/textures/<txd>/<texture>.png and leaves out names longer than a
// texture name holds (format.md 8.2, 13.1).
void CheckClothesTextures(const ValidationInput& input, const vfs::FileIndex& index,
                          Report& report) {
    constexpr size_t kExtension = 4;
    for (const vfs::FileEntry* file : index.LooseFilesUnder(convert::kClothesTexturesDir)) {
        const std::string name(vfs::LastSegment(file->path));
        if (!input.assetPath.empty() || !input.IsTarget(file->layer) ||
            name.size() <= kExtension ||
            !vfs::EqualsIgnoreCase(name.substr(name.size() - kExtension), ".png")) {
            continue;
        }
        report.SetAsset(std::string(vfs::ParentPath(file->path)));
        if (name.size() - kExtension > game::kMaxTextureName) {
            report.Warning(name, "texture name longer than 31 characters; the loader leaves it "
                                 "out",
                           "rename the file");
        }
        std::vector<uint8_t> bytes;
        if (core::ReadWholeFile(file->physical, bytes)) {
            NotePngDepth(report, name, bytes);
        }
    }
}

}  // namespace

size_t Validate(const ValidationInput& input, const Schemas& schemas, Report& report) {
    std::vector<std::string> notes = input.notes;
    vfs::FileIndex index;
    index.Build(input.layers, notes);
    AddInputNotes(input, notes, report);
    core::SetLogSink(CollectLine);
    const CheckContext context = {schemas, index, report, input.hasBase};
    size_t checked = 0;
    if (!input.looseGlb.empty()) {
        report.SetAsset(core::Narrow(input.looseGlb));
        CheckLooseGlb(context, input.looseGlb, input.looseGlbPath);
        DrainLoaderLog(report);
        ++checked;
    }
    for (const vfs::AssetEntry& entry : index.Assets()) {
        for (const vfs::AssetSource& source : entry.sources) {
            if (!input.IsTarget(source.layer) || !Selected(input, entry)) {
                continue;
            }
            report.SetAsset(input.targets.size() > 1
                                ? entry.path + " (" + input.layers[source.layer].name + ")"
                                : entry.path);
            CheckAssetSource(context, entry, source);
            DrainLoaderLog(report);
            ++checked;
        }
    }
    core::SetLogSink(nullptr);
    checked += CheckCutsceneData(context, input);
    CheckTextureSetDictionaries(input, index, report);
    CheckClothesTextures(input, index, report);
    if (!input.targets.empty()) {
        RunRegistry(input, index, report);
    }
    return checked;
}

}  // namespace validate
