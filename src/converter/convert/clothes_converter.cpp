#include "converter/convert/clothes_converter.h"

#include "converter/convert/asset_glb.h"
#include "converter/convert/clothes_scene.h"
#include "converter/convert/material_builder.h"
#include "converter/convert/texture_binder.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/json_writer.h"

namespace convert {

namespace {

constexpr const char* kGenerator = "ResourceConverter";

}

std::filesystem::path ClothesItemGlbPath(const std::filesystem::path& outDir,
                                         const std::string& item) {
    return AssetGlbPath(outDir, std::string(kClothesModelsDir) + "/" + item);
}

std::filesystem::path ClothesTextureDirectory(const std::filesystem::path& outDir,
                                              const std::string& name) {
    return outDir / std::filesystem::u8path(kBaseContentDir) /
           std::filesystem::u8path(kClothesTexturesDir) / std::filesystem::u8path(name);
}

std::string BuildClothesData(const ClothesUse& use) {
    JsonWriter json(true);
    json.BeginObject();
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
    return json.Text();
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
    TextureBinder binder(document, noTextures, noTextures, "");
    MaterialBuilder materials(document, binder, result.notes);
    if (!BuildClothesScene(model, item, materials, document, result.notes, error)) {
        return false;
    }
    result.glb = ClothesItemGlbPath(outDir, item);
    return AddAssetData(document, BuildClothesData(use), error) &&
           WriteAssetGlb(document, result.glb, error);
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
    const std::vector<const TextureImage*> textures = FoundTextures(dictionary);
    for (const TextureImage* texture : textures) {
        if (texture->name.empty()) {
            error = "a texture has no name";
            return false;
        }
    }
    if (textures.size() != dictionary.textures.size()) {
        result.notes.push_back(std::to_string(dictionary.textures.size() - textures.size()) +
                               " textures hidden by a later texture of the same name");
    }
    if (textures.size() > 1) {
        result.notes.push_back(std::to_string(textures.size()) +
                               " textures; the loader adds them in descending name order, "
                               "which is the TXD's; the clothes builder composites the first "
                               "and looks the others up by name");
    }
    result.png = ClothesTextureDirectory(outDir, name);
    if (!MakeDirectories(result.png, error)) {
        return false;
    }
    for (const TextureImage* texture : textures) {
        std::vector<uint8_t> png;
        if (!EncodePng(*texture, png, error) ||
            !WriteFileBytes(result.png / std::filesystem::u8path(texture->name + ".png"),
                            png.data(), png.size(), error)) {
            return false;
        }
    }
    return true;
}

}
