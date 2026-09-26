#include "converter/convert/ped_converter.h"

#include "converter/ascii_text.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/material_builder.h"
#include "converter/convert/ped_manifest.h"
#include "converter/convert/ped_scene.h"
#include "converter/convert/texture_binder.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_writer.h"

#include <set>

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

// Textures of the dictionary that no material samples. The engine looks up
// ped textures by name (the hand-signal skin is the one named like the ped),
// so they stay in the dictionary as loose PNG files.
bool WriteLooseTextures(const SourceModel& model, const TextureDictionary& textures,
                        const std::filesystem::path& directory, PedConversion& result,
                        std::string& error) {
    std::set<std::string> sampled;
    for (const SourceGeometry& geometry : model.geometries) {
        for (const SourceMaterial& material : geometry.materials) {
            if (material.textured) {
                sampled.insert(ToLowerAscii(material.texture));
            }
        }
    }
    for (const TextureImage& texture : textures.textures) {
        if (sampled.count(ToLowerAscii(texture.name)) != 0) {
            continue;
        }
        std::vector<uint8_t> png;
        if (!EncodePng(texture, png, error) ||
            !WriteFileBytes(directory / std::filesystem::u8path(texture.name + ".png"),
                            png.data(), png.size(), error)) {
            return false;
        }
        result.looseTextures.push_back(texture.name);
    }
    return true;
}

bool BuildManifest(const PedSource& source, std::string& manifest, std::string& error) {
    if (source.loadedByName) {
        manifest = BuildLoadedByNameManifest();
        return true;
    }
    return BuildPedManifest(source.definition, manifest, error);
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
    std::string manifest;
    if (!BuildManifest(source, manifest, error) ||
        !files.ReadImgEntry(source.model + ".dff", dff, error) ||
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
    if (materials.DroppedReflections() > 0) {
        result.notes.push_back(std::to_string(materials.DroppedReflections()) +
                               " reflection material plugins without an environment map dropped");
    }
    const std::filesystem::path directory = PedDirectory(outDir, source.model);
    result.glb = directory / std::filesystem::u8path(source.model + ".glb");
    result.manifest = directory / "asset.json";
    return MakeDirectories(directory, error) && gltf::WriteGlb(document, result.glb, error) &&
           WriteFileText(result.manifest, manifest, error) &&
           WriteLooseTextures(model, modelTextures, directory, result, error);
}

}
