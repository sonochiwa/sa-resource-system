#include "converter/convert/cutscene_models.h"

#include "converter/ascii_text.h"
#include "converter/convert/cutscene_scene.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/loose_textures.h"
#include "converter/convert/material_builder.h"
#include "converter/convert/ped_bones.h"
#include "converter/convert/ped_catalog.h"
#include "converter/convert/ped_converter.h"
#include "converter/convert/texture_binder.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_writer.h"
#include "converter/ide_catalog.h"
#include "converter/json_writer.h"

#include <set>

namespace convert {

namespace {

constexpr const char* kGenerator = "ResourceConverter";
constexpr const char* kPedArchive = "models/gta3.img";

void AddUnnamedDffs(GameFiles& files, const std::string& archive, const std::string& directory,
                    const std::set<std::string>& named, bool skinnedOnly,
                    std::vector<NamedClumpSource>& clumps, std::vector<std::string>& skipped) {
    for (const std::string& entry : files.ImgEntryNames()) {
        std::string model;
        std::string extension;
        SplitFileName(entry, model, extension);
        if (extension != "dff" || named.count(model) != 0) {
            continue;
        }
        if (skinnedOnly) {
            const size_t nodes = SkinnedHierarchyNodes(files, entry);
            if (nodes == 0 || nodes == kStockBoneCount) {
                continue;
            }
        }
        const bool hasTxd = files.HasImgEntry(model + ".txd");
        if (!hasTxd) {
            skipped.push_back(model + " (" + archive +
                              "): no same-name TXD; the game gives it the generic dictionary");
        }
        clumps.push_back(NamedClumpSource{model, archive, directory, hasTxd});
    }
}

}

bool ListNamedClumps(const std::filesystem::path& gameDir, std::vector<NamedClumpSource>& clumps,
                     std::vector<std::string>& skipped, std::string& error) {
    IdeCatalog catalog;
    if (!LoadIdeCatalog(gameDir, catalog, error)) {
        return false;
    }
    std::set<std::string> named;
    for (const IdeModel& model : catalog.models) {
        named.insert(ToLowerAscii(model.model));
    }
    GameFiles cutscene;
    GameFiles peds;
    if (!cutscene.Open(gameDir, error, kCutsceneArchive) ||
        !peds.Open(gameDir, error, kPedArchive)) {
        return false;
    }
    AddUnnamedDffs(cutscene, kCutsceneArchive, kCutsceneModelsDir, named, false, clumps, skipped);
    AddUnnamedDffs(peds, kPedArchive, kPedsDir, named, true, clumps, skipped);
    return true;
}

GameFiles* NamedClumpArchives::For(const std::filesystem::path& gameDir, const std::string& archive,
                                   std::string& error) {
    auto found = archives.find(archive);
    if (found != archives.end()) {
        return &found->second;
    }
    GameFiles& files = archives[archive];
    if (!files.Open(gameDir, error, archive)) {
        archives.erase(archive);
        return nullptr;
    }
    return &files;
}

std::filesystem::path NamedClumpDirectory(const std::filesystem::path& outDir,
                                          const NamedClumpSource& source) {
    return outDir / std::filesystem::u8path(kBaseContentDir) /
           std::filesystem::u8path(source.directory) / std::filesystem::u8path(source.model);
}

std::string BuildNamedClumpManifest(const std::vector<const TextureImage*>& looseTextures) {
    JsonWriter json;
    json.BeginObject();
    json.IntField("formatVersion", 1);
    json.StringField("type", "clump");
    json.BoolField("loadedByName", true);
    WriteLooseTextureSettings(json, looseTextures);
    json.EndObject();
    return json.Text();
}

bool ConvertNamedClump(GameFiles& archive, LibrwSession& session, const NamedClumpSource& source,
                       const std::filesystem::path& outDir, NamedClumpConversion& result,
                       std::string& error) {
    std::vector<uint8_t> dff;
    SourceModel model;
    TextureDictionary modelTextures;
    const TextureDictionary noSharedTextures;
    if (!archive.ReadImgEntry(source.model + ".dff", dff, error) ||
        !LoadSourceModel(session, dff, model, error)) {
        return false;
    }
    if (source.hasTxd) {
        std::vector<uint8_t> txd;
        if (!archive.ReadImgEntry(source.model + ".txd", txd, error) ||
            !LoadTextureDictionary(session, txd, source.model, modelTextures, error)) {
            return false;
        }
    }
    result.notes.insert(result.notes.end(), model.unsupported.begin(), model.unsupported.end());
    if (model.lights > 0) {
        result.notes.push_back(std::to_string(model.lights) +
                               " clump lights dropped; the game never reads them");
    }
    gltf::Document document;
    document.generator = kGenerator;
    TextureBinder binder(document, noSharedTextures, modelTextures, "", outDir / kTextureCacheDir);
    MaterialBuilder materials(document, binder, result.notes);
    materials.DropUnresolvedEffectTextures();
    if (!BuildClumpScene(model, source.model, materials, document, result.notes, error)) {
        return false;
    }
    const std::vector<const TextureImage*> loose = binder.UnusedModelTextures();
    for (const TextureImage* texture : loose) {
        result.looseTextures.push_back(texture->name);
    }
    const std::filesystem::path directory = NamedClumpDirectory(outDir, source);
    result.glb = directory / std::filesystem::u8path(source.model + ".glb");
    return MakeDirectories(directory, error) && gltf::WriteGlb(document, result.glb, error) &&
           WriteLooseTextures(loose, directory, outDir / kTextureCacheDir, error) &&
           WriteFileText(directory / "asset.json", BuildNamedClumpManifest(loose), error);
}

}
