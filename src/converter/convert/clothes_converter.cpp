#include "converter/convert/clothes_converter.h"

#include "converter/convert/clothes_scene.h"
#include "converter/convert/material_builder.h"
#include "converter/convert/texture_binder.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_writer.h"
#include "converter/json_writer.h"

namespace convert {

namespace {

constexpr const char* kGenerator = "ResourceConverter";

}

std::filesystem::path ClothesItemDirectory(const std::filesystem::path& outDir,
                                           const std::string& item) {
    return outDir / std::filesystem::u8path(kBaseContentDir) /
           std::filesystem::u8path(kClothesModelsDir) / std::filesystem::u8path(item);
}

std::filesystem::path ClothesTexturePath(const std::filesystem::path& outDir,
                                         const std::string& name) {
    return outDir / std::filesystem::u8path(kBaseContentDir) /
           std::filesystem::u8path(kClothesTexturesDir) / std::filesystem::u8path(name + ".png");
}

std::string BuildClothesManifest(const ClothesUse& use) {
    JsonWriter json;
    json.BeginObject();
    json.IntField("formatVersion", 1);
    json.StringField("type", "clothing");
    if (!use.parts.empty() || !use.textures.empty() || !use.cutsceneModel.empty()) {
        json.BeginObjectField("clothes");
        if (!use.parts.empty()) {
            json.BeginArrayField("parts");
            for (const std::string& part : use.parts) {
                json.String(part);
            }
            json.EndArray();
        }
        if (!use.textures.empty()) {
            json.BeginArrayField("textures");
            for (const std::string& texture : use.textures) {
                json.String(texture);
            }
            json.EndArray();
        }
        if (!use.cutsceneModel.empty()) {
            json.StringField("cutsceneModel", use.cutsceneModel);
        }
        json.EndObject();
    }
    json.EndObject();
    return json.Text() + "\n";
}

bool ConvertClothesItem(ClothesArchive& archive, LibrwSession& session, const std::string& item,
                        const ClothesUse& use, const std::filesystem::path& outDir,
                        ClothesConversion& result, std::string& error) {
    std::vector<uint8_t> dff;
    ClothesModel model;
    if (!archive.Read(item + ".dff", dff, error) ||
        !LoadClothesModel(session, dff, model, error)) {
        return false;
    }
    gltf::Document document;
    document.generator = kGenerator;
    const TextureDictionary noTextures;
    TextureBinder binder(document, noTextures, noTextures, "", outDir / kTextureCacheDir);
    MaterialBuilder materials(document, binder, result.notes);
    if (!BuildClothesScene(model, item, materials, document, result.notes, error)) {
        return false;
    }
    const std::filesystem::path directory = ClothesItemDirectory(outDir, item);
    result.glb = directory / std::filesystem::u8path(item + ".glb");
    result.manifest = directory / "asset.json";
    return MakeDirectories(directory, error) && gltf::WriteGlb(document, result.glb, error) &&
           WriteFileText(result.manifest, BuildClothesManifest(use), error);
}

bool ReadClothesTexture(ClothesArchive& archive, LibrwSession& session, const std::string& name,
                        TextureDictionary& dictionary, std::string& error) {
    std::vector<uint8_t> txd;
    if (!archive.Read(name + ".txd", txd, error) ||
        !LoadTextureDictionary(session, txd, name, dictionary, error)) {
        return false;
    }
    if (dictionary.textures.empty()) {
        error = "the dictionary has no texture";
        return false;
    }
    return true;
}

bool ConvertClothesTexture(ClothesArchive& archive, LibrwSession& session,
                           const std::string& name, const std::filesystem::path& outDir,
                           ClothesConversion& result, std::string& error) {
    TextureDictionary dictionary;
    if (!ReadClothesTexture(archive, session, name, dictionary, error)) {
        return false;
    }
    const TextureImage& first = dictionary.textures.front();
    for (size_t i = 1; i < dictionary.textures.size(); ++i) {
        result.notes.push_back("texture " + dictionary.textures[i].name +
                               " follows the first; the clothes builder never reads it");
    }
    std::vector<uint8_t> png;
    result.png = ClothesTexturePath(outDir, name);
    return EncodePng(first, png, error) &&
           MakeDirectories(result.png.parent_path(), error) &&
           WriteFileBytes(result.png, png.data(), png.size(), error);
}

}
