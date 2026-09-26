#include "converter/convert/paintjob_builder.h"

#include <map>

namespace convert {

namespace {

// CVehicleModelInfo::m_anRemapTxds holds four paintjobs.
constexpr size_t kMaxPaintjobs = 4;

bool LoadFirstTexture(GameFiles& files, LibrwSession& session, const std::string& txd,
                      TextureImage& texture, std::vector<std::string>& notes,
                      std::string& error) {
    std::vector<uint8_t> bytes;
    TextureDictionary dictionary;
    if (!files.ReadImgEntry(txd + ".txd", bytes, error) ||
        !LoadTextureDictionary(session, bytes, txd, dictionary, error)) {
        return false;
    }
    if (dictionary.textures.empty()) {
        error = txd + ".txd has no texture";
        return false;
    }
    if (dictionary.textures.size() > 1) {
        notes.push_back(txd + ".txd: textures after the first are unused by the engine; dropped");
    }
    texture = dictionary.textures.front();
    return true;
}

// Adds the variant to every primitive that uses one of the copied materials.
void MapVariant(gltf::Document& document, int variant, const std::map<int, int>& copies) {
    for (gltf::Mesh& mesh : document.meshes) {
        for (gltf::Primitive& primitive : mesh.primitives) {
            const auto found = copies.find(primitive.material);
            if (found != copies.end()) {
                primitive.variants.push_back(gltf::VariantMapping{variant, found->second});
            }
        }
    }
}

}

bool BuildPaintjobs(GameFiles& files, LibrwSession& session, const std::string& model,
                    MaterialBuilder& materials, TextureBinder& textures,
                    gltf::Document& document, std::vector<std::string>& notes,
                    std::string& error) {
    const std::vector<std::string> txds = files.PaintjobTxds(model);
    if (txds.empty()) {
        return true;
    }
    if (materials.RemapMaterials().empty()) {
        notes.push_back("paintjob TXDs without a remap material are not converted");
        return true;
    }
    for (size_t k = 0; k < txds.size(); ++k) {
        if (k == kMaxPaintjobs) {
            notes.push_back("paintjob TXDs after the fourth are unused by the engine; dropped");
            break;
        }
        TextureImage paintjob;
        if (!LoadFirstTexture(files, session, txds[k], paintjob, notes, error)) {
            return false;
        }
        const int variant = static_cast<int>(document.variants.size());
        document.variants.push_back(txds[k]);
        std::map<int, int> copies;
        for (const auto& remap : materials.RemapMaterials()) {
            const int material = remap.first;
            const int texture = textures.EmbeddedTexture(paintjob, error);
            const int copy = texture < 0 ? -1
                                         : materials.PaintjobCopy(material, texture, paintjob,
                                                                  txds[k], error);
            if (copy < 0) {
                return false;
            }
            copies[material] = copy;
        }
        MapVariant(document, variant, copies);
    }
    return true;
}

}
