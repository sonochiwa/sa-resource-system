#include "converter/convert/ped_converter.h"

#include "converter/convert/dff_model.h"
#include "converter/convert/loose_textures.h"
#include "converter/convert/material_builder.h"
#include "converter/convert/ped_manifest.h"
#include "converter/convert/ped_scene.h"
#include "converter/convert/texture_binder.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_writer.h"


namespace convert {

namespace {

constexpr const char* kGenerator = "ResourceConverter";

void NoteSource(const SourceModel& source, std::vector<std::string>& notes) {
    notes.insert(notes.end(), source.unsupported.begin(), source.unsupported.end());
    if (source.hasUvAnimations) {
        notes.push_back("UV animation dictionary is not converted");
    }
    if (source.lights > 0) {
        notes.push_back(std::to_string(source.lights) +
                        " clump lights dropped; the game never reads them");
    }
}

bool BuildManifest(const PedSource& source, const std::vector<const TextureImage*>& loose,
                   std::string& manifest, std::string& error) {
    if (source.loadedByName) {
        manifest = BuildLoadedByNameManifest(loose);
        return true;
    }
    return BuildPedManifest(source.definition, loose, manifest, error);
}

}

std::filesystem::path PedDirectory(const std::filesystem::path& outDir, const std::string& model) {
    return outDir / std::filesystem::u8path(kBaseContentDir) / std::filesystem::u8path(kPedsDir) /
           std::filesystem::u8path(model);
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
    TextureBinder binder(document, noSharedTextures, modelTextures, "", outDir / kTextureCacheDir);
    MaterialBuilder materials(document, binder, result.notes);
    if (!BuildPedScene(model, source.model, materials, document, result.notes, error)) {
        return false;
    }
    const std::vector<const TextureImage*> loose = binder.UnusedModelTextures();
    std::string manifest;
    if (!BuildManifest(source, loose, manifest, error)) {
        return false;
    }
    for (const TextureImage* texture : loose) {
        result.looseTextures.push_back(texture->name);
    }
    const std::filesystem::path directory = PedDirectory(outDir, source.model);
    result.glb = directory / std::filesystem::u8path(source.model + ".glb");
    result.manifest = directory / "asset.json";
    return MakeDirectories(directory, error) && gltf::WriteGlb(document, result.glb, error) &&
           WriteLooseTextures(loose, directory, outDir / kTextureCacheDir, error) &&
           WriteFileText(result.manifest, manifest, error);
}

}
