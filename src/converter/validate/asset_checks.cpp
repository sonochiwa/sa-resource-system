#include "converter/validate/asset_checks.h"

#include "converter/validate/dds_checks.h"
#include "converter/validate/extras_checks.h"
#include "converter/validate/glb_validation.h"
#include "converter/validate/texture_checks.h"
#include "core/file.h"
#include "core/module.h"
#include "game/texture_types.h"
#include "registry/asset.h"
#include "registry/glb_facts.h"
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

// Files directly inside the texture folder, by name relative to it.
struct FolderFiles {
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

FolderFiles ListFiles(const vfs::AssetEntry& entry, const vfs::AssetSource& source) {
    FolderFiles listing;
    for (const vfs::FileEntry& file : source.files) {
        listing.files.emplace_back(file.path.substr(entry.path.size() + 1), &file);
    }
    return listing;
}

// The compression and mipmaps a PNG of a texture folder loads with: the
// folder's defaults, then its entry, mipmaps off by default (format.md
// 13.4).
void PngSettings(const core::JsonValue& manifest, const std::string& texture,
                 std::string& compression, bool& mipmaps) {
    const core::JsonValue* textures = manifest.Find("textures");
    const core::JsonValue* entries[] = {manifest.Find("defaults"),
                                        textures ? textures->Find(texture.c_str()) : nullptr};
    compression = "auto";
    mipmaps = false;
    for (const core::JsonValue* entry : entries) {
        if (entry && entry->IsObject()) {
            compression = entry->StringOr("compression", compression.c_str());
            mipmaps = entry->BoolOr("mipmaps", mipmaps);
        }
    }
}

// The PNG files of a texture folder, the DDS beside each and the settings
// asset.json keys by their names.
void CheckPngFiles(const FolderFiles& files, const core::JsonValue& manifest, Report& report) {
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
        if (Stem(name).size() > game::kMaxTextureName) {
            report.Warning(name, "texture name longer than 31 characters; the loader leaves it "
                                 "out",
                           "rename the file");
        }
        NotePngDepth(report, name, bytes);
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
            report.Warning(kManifestName, "textures." + name + " names no PNG file of the folder",
                           "add " + name + ".png or remove the entry");
        }
    }
}

void CheckOtherFiles(const FolderFiles& files, Report& report) {
    for (const auto& [name, file] : files.files) {
        const std::string extension = Extension(name);
        if (vfs::PathKey(name) == kManifestName || extension == ".png" ||
            (extension == ".dds" && files.Find(Stem(name) + ".png"))) {
            continue;
        }
        if (extension == ".dds") {
            report.Warning(name, "no PNG of that name: a DDS is used only with its PNG",
                           "add " + Stem(name) + ".png or delete the DDS");
        } else {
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

// A folder with asset.json is a texture folder (format.md 13.4); any other
// asset is one glb that carries its data.
void CheckTextureFolder(const CheckContext& context, const vfs::AssetEntry& entry,
                        const vfs::AssetSource& source) {
    Report& report = context.report;
    const FolderFiles files = ListFiles(entry, source);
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
    if (manifest.StringOr("type", "") != registry::TypeName(registry::AssetType::kTextureSet)) {
        report.Error(kManifestName,
                     "asset.json belongs only in texture folders; the loader ignores this "
                     "folder",
                     "make the model one glb, " + entry.path + ".glb, with this data on its "
                     "root node (format.md 3, 4): export it with the Resource System add-on");
        return;
    }
    ReportSchemaIssues(context.schemas.extras, manifest, "#/$defs/textureSet", "", kManifestName,
                       true, report);
    CheckPngFiles(files, manifest, report);
    CheckOtherFiles(files, report);
    CheckTextureSet(entry, source, report);
}

// The type the registry gives the glb (format.md 3): its folder's, and in
// objects the one its data names.
std::string GlbType(const vfs::AssetEntry& entry, const vfs::FileEntry& glb) {
    registry::GlbFacts facts;
    core::JsonValue data;
    std::string error;
    if (registry::ReadGlbFacts(glb.physical, facts, error)) {
        registry::ParseAssetData(facts, data, error);
    }
    return registry::TypeName(registry::TypeOf(entry.category, data));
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
    if (entry.IsDirectory()) {
        CheckTextureFolder(context, entry, source);
        return;
    }
    const vfs::FileEntry& glb = source.files.front();
    GlbSubject subject;
    subject.physical = glb.physical;
    subject.logicalPath = glb.path;
    subject.fileName = std::string(vfs::LastSegment(glb.path));
    subject.type = GlbType(entry, glb);
    subject.modelName = std::string(vfs::LastSegment(entry.path));
    CheckGlbFile(context, subject);
}

void CheckLooseGlb(const CheckContext& context, const std::wstring& physical,
                   const std::string& logicalPath) {
    GlbSubject subject;
    subject.physical = physical;
    subject.logicalPath = logicalPath;
    subject.fileName = core::Narrow(physical.substr(physical.find_last_of(L"\\/") + 1));
    subject.modelName = Stem(subject.fileName);
    context.report.Warning(subject.fileName,
                           "the glb is in no category folder (vehicles, peds, objects, ...), so "
                           "neither its asset type nor the data of its root node is checked",
                           "export it into the category folder of its type inside the mod");
    CheckGlbFile(context, subject);
}

}  // namespace validate
