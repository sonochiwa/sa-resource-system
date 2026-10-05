#include "converter/convert/ped_converter.h"

#include "converter/convert/asset_glb.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/material_builder.h"
#include "converter/convert/ped_data.h"
#include "converter/convert/ped_scene.h"
#include "converter/convert/texture_binder.h"
#include "converter/convert/unused_textures.h"

namespace convert {

namespace {

constexpr const char* kGenerator = "ResourceConverter";

void NoteSource(const SourceModel& source, std::vector<std::string>& notes) {
    notes.insert(notes.end(), source.unsupported.begin(), source.unsupported.end());
    if (source.hasUvAnimations) {
        notes.push_back("UV animation dictionary is not converted");
    }
    NoteClumpLights(source, notes);
}

bool BuildData(const PedSource& source, const std::vector<const TextureImage*>& unused,
               std::string& data, std::string& error) {
    if (source.loadedByName) {
        data = BuildLoadedByNameData(unused);
        return true;
    }
    return BuildPedData(source.definition, unused, data, error);
}

}

std::filesystem::path PedGlbPath(const std::filesystem::path& outDir, const std::string& model) {
    return AssetGlbPath(outDir, std::string(kPedsDir) + "/" + model);
}

bool ConvertPed(GameFiles& files, LibrwSession& session, const PedSource& source,
                const std::filesystem::path& outDir, PedConversion& result, std::string& error) {
    std::vector<uint8_t> dff;
    std::vector<uint8_t> txd;
    SourceModel model;
    TextureDictionary modelTextures;
    const TextureDictionary noSharedTextures;
    if (!files.ReadImgEntry(source.model + ".dff", dff, error) ||
        !LoadSourceModel(session, dff, model, error) ||
        !files.ReadImgEntry(source.txd + ".txd", txd, error) ||
        !LoadTextureDictionary(session, txd, source.txd, modelTextures, error)) {
        return false;
    }
    NoteSource(model, result.notes);
    gltf::Document document;
    document.generator = kGenerator;
    TextureBinder binder(document, noSharedTextures, modelTextures, "");
    MaterialBuilder materials(document, binder, result.notes);
    if (!BuildPedScene(model, source.model, materials, document, result.notes, error)) {
        return false;
    }
    const std::vector<const TextureImage*> unused = binder.UnusedModelTextures();
    std::string data;
    if (!BuildData(source, unused, data, error)) {
        return false;
    }
    for (const TextureImage* texture : unused) {
        result.unusedTextures.push_back(texture->name);
    }
    result.glb = PedGlbPath(outDir, source.model);
    return EmbedUnusedTextures(binder, unused, error) && AddAssetData(document, data, error) &&
           WriteAssetGlb(document, result.glb, error);
}

}
