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

#include <algorithm>
#include <set>

namespace convert {

namespace {

constexpr const char* kGenerator = "ResourceConverter";
constexpr const char* kPedArchive = "models/gta3.img";
constexpr const char* kVehicleTxdName = "vehicle";

std::vector<std::string> ParentChain(const IdeCatalog& catalog, const std::string& txd) {
    std::vector<std::string> chain;
    for (auto found = catalog.txdParents.find(txd);
         found != catalog.txdParents.end() && found->second != kVehicleTxdName &&
         std::find(chain.begin(), chain.end(), found->second) == chain.end() &&
         found->second != txd;
         found = catalog.txdParents.find(found->second)) {
        chain.push_back(found->second);
    }
    return chain;
}

// Which DFFs without an IDE line a pass takes: all of them, the skinned ones
// without the stock ped hierarchy, or the ones without a skin.
enum class Skin { kAny, kOtherHierarchy, kNone };

void AddUnnamedDffs(GameFiles& files, const std::string& archive, const std::string& directory,
                    const IdeCatalog& catalog, const std::set<std::string>& named, Skin skin,
                    std::vector<NamedClumpSource>& clumps, std::vector<std::string>& skipped) {
    for (const std::string& entry : files.ImgEntryNames()) {
        std::string model;
        std::string extension;
        SplitFileName(entry, model, extension);
        if (extension != "dff" || named.count(model) != 0) {
            continue;
        }
        if (skin != Skin::kAny) {
            const size_t nodes = SkinnedHierarchyNodes(files, entry);
            const bool wanted = skin == Skin::kNone ? nodes == 0
                                                    : nodes != 0 && nodes != kStockBoneCount;
            if (!wanted) {
                continue;
            }
        }
        const bool hasTxd = files.HasImgEntry(model + ".txd");
        if (!hasTxd) {
            skipped.push_back(model + " (" + archive +
                              "): no same-name TXD; the game gives it the generic dictionary");
        }
        clumps.push_back(
            NamedClumpSource{model, archive, directory, hasTxd, ParentChain(catalog, model)});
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
    AddUnnamedDffs(cutscene, kCutsceneArchive, kCutsceneModelsDir, catalog, named, Skin::kAny,
                   clumps, skipped);
    AddUnnamedDffs(peds, kPedArchive, kPedsDir, catalog, named, Skin::kOtherHierarchy, clumps,
                   skipped);
    AddUnnamedDffs(peds, kPedArchive, kNamedObjectsDir, catalog, named, Skin::kNone, clumps,
                   skipped);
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

bool LoadNamedClumpTextures(GameFiles& archive, GameFiles& parents, LibrwSession& session,
                            const NamedClumpSource& source, TextureDictionary& textures,
                            size_t& ownCount, std::string& error) {
    std::vector<uint8_t> txd;
    if (source.hasTxd && (!archive.ReadImgEntry(source.model + ".txd", txd, error) ||
                          !LoadTextureDictionary(session, txd, source.model, textures, error))) {
        return false;
    }
    textures.name = source.model;
    ownCount = textures.textures.size();
    for (const std::string& parent : source.parentTxds) {
        TextureDictionary inherited;
        if (!parents.ReadImgEntry(parent + ".txd", txd, error) ||
            !LoadTextureDictionary(session, txd, parent, inherited, error)) {
            return false;
        }
        for (TextureImage& texture : inherited.textures) {
            if (!textures.Find(texture.name)) {
                textures.textures.push_back(std::move(texture));
            }
        }
    }
    return true;
}

std::string SharedVehicleUri(const NamedClumpSource& source) {
    std::string uri = "../";
    for (const char c : source.directory) {
        uri += c == '/' ? "../" : "";
    }
    return uri + "../" + kSharedVehicleTexturesDir + "/";
}

bool ConvertNamedClump(GameFiles& archive, GameFiles& parents, LibrwSession& session,
                       const TextureDictionary& vehicleTextures, const NamedClumpSource& source,
                       const std::filesystem::path& outDir, NamedClumpConversion& result,
                       std::string& error) {
    std::vector<uint8_t> dff;
    SourceModel model;
    TextureDictionary modelTextures;
    size_t ownCount = 0;
    if (!archive.ReadImgEntry(source.model + ".dff", dff, error) ||
        !LoadSourceModel(session, dff, model, error) ||
        !LoadNamedClumpTextures(archive, parents, session, source, modelTextures, ownCount,
                                error)) {
        return false;
    }
    result.notes.insert(result.notes.end(), model.unsupported.begin(), model.unsupported.end());
    if (model.lights > 0) {
        result.notes.push_back(std::to_string(model.lights) +
                               " clump lights dropped; the game never reads them");
    }
    for (const std::string& parent : source.parentTxds) {
        result.notes.push_back("textures of the parent dictionary " + parent +
                               " that materials use are copied in");
    }
    gltf::Document document;
    document.generator = kGenerator;
    TextureBinder binder(document, vehicleTextures, modelTextures, SharedVehicleUri(source),
                         outDir / kTextureCacheDir);
    MaterialBuilder materials(document, binder, result.notes);
    materials.DropUnresolvedEffectTextures();
    if (!BuildClumpScene(model, source.model, materials, document, result.notes, error)) {
        return false;
    }
    // Only the own dictionary's unused textures are kept; a parent's stay
    // with the parent.
    std::vector<const TextureImage*> loose;
    for (const TextureImage* texture : binder.UnusedModelTextures()) {
        if (texture < modelTextures.textures.data() + ownCount) {
            loose.push_back(texture);
            result.looseTextures.push_back(texture->name);
        }
    }
    const std::filesystem::path directory = NamedClumpDirectory(outDir, source);
    result.glb = directory / std::filesystem::u8path(source.model + ".glb");
    return MakeDirectories(directory, error) && gltf::WriteGlb(document, result.glb, error) &&
           WriteLooseTextures(loose, directory, outDir / kTextureCacheDir, error) &&
           WriteFileText(directory / "asset.json", BuildNamedClumpManifest(loose), error);
}

}
