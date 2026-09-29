#include "converter/gltf/texture_array.h"

#include "converter/json_writer.h"

#include <vector>

namespace gltf {

namespace {

constexpr const char* kDdsExtension = "MSFT_texture_dds";
// The key as cgltf's writer puts it on a line of its own.
constexpr char kExtensionsUsed[] = "\"extensionsUsed\": [";

std::vector<Texture> AllTextures(const Document& document) {
    std::vector<Texture> textures = document.textures;
    std::vector<bool> textured(document.images.size(), false);
    for (const Texture& texture : textures) {
        textured[static_cast<size_t>(texture.image)] = true;
    }
    for (size_t i = 0; i < document.images.size(); ++i) {
        if (document.images[i].dds >= 0 && !textured[i]) {
            textures.push_back(Texture{static_cast<int>(i), -1});
        }
    }
    return textures;
}

}

bool AddTextureArray(const Document& document, std::string& json, std::string& error) {
    const std::vector<Texture> textures = AllTextures(document);
    if (textures.empty()) {
        return true;
    }
    bool dds = false;
    JsonWriter writer(true);
    writer.BeginArray();
    for (const Texture& texture : textures) {
        writer.BeginObject();
        writer.IntField("source", texture.image);
        if (texture.sampler >= 0) {
            writer.IntField("sampler", texture.sampler);
        }
        const int image = document.images[static_cast<size_t>(texture.image)].dds;
        if (image >= 0) {
            writer.BeginObjectField("extensions");
            writer.BeginObjectField(kDdsExtension);
            writer.IntField("source", image);
            writer.EndObject();
            writer.EndObject();
            dds = true;
        }
        writer.EndObject();
    }
    writer.EndArray();
    std::string members = ",\n  \"textures\": " + writer.Text();
    const size_t used = json.find(kExtensionsUsed);
    if (dds && used != std::string::npos) {
        json.insert(used + sizeof(kExtensionsUsed) - 1,
                    std::string("\n    \"") + kDdsExtension + "\",");
    } else if (dds) {
        members += std::string(",\n  \"extensionsUsed\": [\"") + kDdsExtension + "\"]";
    }
    const size_t close = json.find_last_of('}');
    const size_t last = close == std::string::npos || close == 0
                            ? std::string::npos
                            : json.find_last_not_of(" \r\n\t", close - 1);
    if (last == std::string::npos) {
        error = "the glTF JSON has no top-level object";
        return false;
    }
    json.insert(last + 1, members);
    return true;
}

}
