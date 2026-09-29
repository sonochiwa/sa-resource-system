#include "converter/validate/asset_checks.h"

#include "converter/validate/dds_checks.h"
#include "converter/validate/extras_checks.h"
#include "converter/validate/glb_validation.h"
#include "converter/validate/texture_checks.h"
#include "core/file.h"
#include "core/module.h"
#include "limits/handling_values.h"
#include "ui/texture_sets.h"
#include "vfs/logical_path.h"

#include <cstdlib>
#include <set>

namespace validate {
namespace {

constexpr char kManifestName[] = "asset.json";
constexpr char kByteMarker[] = "near byte ";

std::string Extension(const std::string& name) {
    const size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? std::string() : vfs::PathKey(name.substr(dot));
}

std::string Stem(const std::string& name) {
    const size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

// Files directly inside the asset directory, by name relative to it.
struct AssetFiles {
    std::vector<std::pair<std::string, const vfs::FileEntry*>> files;

    const vfs::FileEntry* Find(const std::string& name) const {
        for (const auto& [relative, file] : files) {
            if (vfs::PathKey(relative) == vfs::PathKey(name)) {
                return file;
            }
        }
        return nullptr;
    }
};

AssetFiles ListFiles(const vfs::AssetEntry& entry, const vfs::AssetSource& source) {
    AssetFiles listing;
    for (const vfs::FileEntry& file : source.files) {
        listing.files.emplace_back(file.path.substr(entry.path.size() + 1), &file);
    }
    return listing;
}

void CheckColors(const core::JsonValue& manifest, Report& report) {
    const core::JsonValue* colors = manifest.Find("colors");
    if (!colors || !colors->IsArray() || colors->Items().empty()) {
        return;
    }
    const size_t length = colors->Items().front().Items().size();
    for (const core::JsonValue& combination : colors->Items()) {
        if (combination.Items().size() != length) {
            report.Error(kManifestName, "colors mixes combinations of 2 and 4 colours",
                         "give every combination the same number of colours");
            return;
        }
    }
}

// The loader takes each column group of handling as a whole: a group with a
// missing or invalid key is replaced by the base line's (format.md 5.7).
void CheckHandlingGroups(const core::JsonValue& manifest, Report& report) {
    const core::JsonValue* handling = manifest.Find("handling");
    if (!handling || !handling->IsObject()) {
        return;
    }
    game::HandlingRecord car = {};
    game::BikeHandlingRecord bike = {};
    game::FlyingHandlingRecord flying = {};
    game::BoatHandlingRecord boat = {};
    const auto warn = [&report](limits::HandlingValues values, const char* group,
                                const std::string& error) {
        if (values == limits::HandlingValues::kIncomplete) {
            report.Warning(kManifestName,
                           std::string("handling: the ") + group + " group is incomplete (" +
                               error + "); the loader uses the base line's values instead",
                           "give every key of the group to change it");
        }
    };
    std::string error;
    warn(limits::ReadCarHandling(*handling, car, error), "car", error);
    error.clear();
    warn(limits::ReadBikeHandling(*handling, bike, error), "bike", error);
    error.clear();
    warn(limits::ReadFlyingHandling(*handling, flying, error), "flying", error);
    error.clear();
    warn(limits::ReadBoatHandling(*handling, boat, error), "boat", error);
}

// The compression and mipmaps a PNG of the asset loads with: a texture
// folder's defaults and entry, mipmaps off by default, or a model's
// asset.json textures entry (format.md 13.3, 13.4).
void PngSettings(const core::JsonValue& manifest, const std::string& texture,
                 std::string& compression, bool& mipmaps) {
    const bool folder = manifest.StringOr("type", "") == "textureSet";
    const core::JsonValue* textures = manifest.Find("textures");
    const core::JsonValue* entries[] = {folder ? manifest.Find("defaults") : nullptr,
                                        textures ? textures->Find(texture.c_str()) : nullptr};
    compression = "auto";
    mipmaps = !folder;
    for (const core::JsonValue* entry : entries) {
        if (entry && entry->IsObject()) {
            compression = entry->StringOr("compression", compression.c_str());
            mipmaps = entry->BoolOr("mipmaps", mipmaps);
        }
    }
}

// PNG files next to the glb (or in a texture set folder), the DDS beside
// each and the settings asset.json keys by their names.
void CheckPngFiles(const AssetFiles& files, const core::JsonValue& manifest, Report& report) {
    std::set<std::string> textures;
    for (const auto& [name, file] : files.files) {
        if (name.find('/') != std::string::npos || Extension(name) != ".png") {
            continue;
        }
        textures.insert(vfs::PathKey(Stem(name)));
        std::vector<uint8_t> bytes;
        const bool png = core::ReadWholeFile(file->physical, bytes) &&
                         SniffImage(bytes.data(), bytes.size()) == ImageFormat::kPng;
        if (!png) {
            report.Error(name, "not a PNG file", "save the texture as PNG");
        }
        if (Stem(name).size() > kMaxTextureName) {
            report.Warning(name, "texture name longer than 31 characters; the loader skips it",
                           "rename the file");
        }
        const vfs::FileEntry* ddsFile = files.Find(Stem(name) + ".dds");
        std::vector<uint8_t> dds;
        std::string compression;
        bool mipmaps = false;
        if (png && ddsFile && core::ReadWholeFile(ddsFile->physical, dds)) {
            PngSettings(manifest, Stem(name), compression, mipmaps);
            CheckDds(report, name, bytes, dds, compression, mipmaps, false);
        }
    }
    const core::JsonValue* settings = manifest.Find("textures");
    for (const auto& [name, value] : settings ? settings->Members()
                                              : std::vector<std::pair<std::string,
                                                                      core::JsonValue>>()) {
        if (textures.count(vfs::PathKey(name)) == 0) {
            report.Warning(kManifestName, "textures." + name + " names no PNG file of the asset",
                           "add " + name + ".png or remove the entry");
        }
    }
}

void CheckOtherFiles(const AssetFiles& files, const std::string& model, Report& report) {
    for (const auto& [name, file] : files.files) {
        const std::string extension = Extension(name);
        if (vfs::PathKey(name) == kManifestName || extension == ".png" ||
            (extension == ".dds" && files.Find(Stem(name) + ".png"))) {
            continue;
        }
        if (extension == ".dds") {
            report.Warning(name, "no PNG of that name: a DDS is used only with its PNG",
                           "add " + Stem(name) + ".png or delete the DDS");
        } else if (extension == ".glb" && vfs::PathKey(name) != vfs::PathKey(model)) {
            report.Warning(name, "not the model file (" + model + "); unused",
                           "delete it, or name it in asset.json model");
        } else if (extension != ".glb") {
            report.Info(name, "not used by the loader");
        }
    }
}

// The loader's texture folder scan (ui/texture_sets.cpp) finds folders only
// in its roots and reads them with ReadTextureSet.
void CheckTextureSet(const vfs::AssetEntry& entry, const vfs::AssetSource& source,
                     Report& report) {
    if (!ui::IsTextureSetLocation(entry.path)) {
        report.Error(kManifestName, "the game looks for texture folders only in ui/<name>, "
                                    "ui/<group>/<name> and textures/<name>; this one is never "
                                    "loaded",
                     "move the folder, e.g. to ui/" + std::string(vfs::LastSegment(entry.path)));
        return;
    }
    ui::TextureSet set;
    std::string error;
    if (!ui::ReadTextureSet(source.directory, entry.path, set, error)) {
        report.Error(kManifestName, "the loader skips the folder: " + error);
        return;
    }
    if (set.files.empty()) {
        report.Info(kManifestName, "no PNG files: the dictionary is empty");
    }
}

}  // namespace

std::string DescribeJsonError(const std::string& text, const std::string& error) {
    const size_t marker = error.find(kByteMarker);
    if (marker == std::string::npos) {
        return error;
    }
    const size_t offset = std::strtoul(error.c_str() + marker + sizeof(kByteMarker) - 1,
                                       nullptr, 10);
    size_t line = 1;
    size_t column = 1;
    for (size_t i = 0; i < offset && i < text.size(); ++i) {
        column = text[i] == '\n' ? 1 : column + 1;
        line += text[i] == '\n';
    }
    return "invalid JSON at line " + std::to_string(line) + ", column " + std::to_string(column);
}

void CheckAssetSource(const CheckContext& context, const vfs::AssetEntry& entry,
                      const vfs::AssetSource& source) {
    Report& report = context.report;
    const AssetFiles files = ListFiles(entry, source);
    const vfs::FileEntry* manifestFile = files.Find(kManifestName);
    std::vector<uint8_t> bytes;
    if (!manifestFile || !core::ReadWholeFile(manifestFile->physical, bytes)) {
        report.Error(kManifestName, "cannot be read");
        return;
    }
    const std::string text(bytes.begin(), bytes.end());
    core::JsonValue manifest;
    std::string error;
    if (!core::ParseJson(text.data(), text.size(), manifest, error)) {
        report.Error(kManifestName, DescribeJsonError(text, error),
                     "fix the syntax: quotes around keys and strings, commas between entries, "
                     "no trailing comma");
        return;
    }
    ReportSchemaIssues(context.schemas.asset, manifest, "#", "", kManifestName, true, report);
    CheckColors(manifest, report);
    const std::string type = manifest.StringOr("type", "");
    if (type == "vehicle") {
        CheckHandlingGroups(manifest, report);
    }
    CheckPngFiles(files, manifest, report);
    const std::string modelName(vfs::LastSegment(entry.path));
    const std::string model = manifest.StringOr("model", (modelName + ".glb").c_str());
    CheckOtherFiles(files, type == "textureSet" ? std::string() : model, report);
    if (type == "textureSet") {
        CheckTextureSet(entry, source, report);
        return;
    }
    const vfs::FileEntry* glb = files.Find(model);
    if (manifest.BoolOr("slot", false) || !glb) {
        return;
    }
    GlbSubject subject;
    subject.physical = glb->physical;
    subject.logicalPath = entry.path + "/" + model;
    subject.fileName = model;
    subject.manifest = &manifest;
    subject.type = type;
    subject.modelName = modelName;
    CheckGlbFile(context, subject);
}

void CheckLooseGlb(const CheckContext& context, const std::wstring& physical,
                   const std::string& logicalPath) {
    GlbSubject subject;
    subject.physical = physical;
    subject.logicalPath = logicalPath;
    subject.fileName = core::Narrow(physical.substr(physical.find_last_of(L"\\/") + 1));
    subject.modelName = Stem(subject.fileName);
    context.report.Warning(subject.fileName, "no asset.json next to the glb: the rules of the "
                                             "asset type (vehicle roles, ped skeleton, ...) are "
                                             "not checked",
                           "export into the asset folder that holds asset.json");
    CheckGlbFile(context, subject);
}

}  // namespace validate
