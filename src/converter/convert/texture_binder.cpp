#include "converter/convert/texture_binder.h"

#include "converter/ascii_text.h"
#include "converter/convert/texture_dds.h"
#include "game/texture_types.h"
#include "vfs/logical_path.h"

namespace convert {

namespace {

constexpr int kRepeat = 10497;
constexpr int kMirroredRepeat = 33648;
constexpr int kClampToEdge = 33071;

// rwTEXTUREADDRESS* 1 wrap, 2 mirror, 3 clamp; 4 (border) has no glTF mode
// and becomes clamp.
int WrapFromRw(uint32_t addressing) {
    switch (addressing) {
    case 2:
        return kMirroredRepeat;
    case 3:
    case 4:
        return kClampToEdge;
    default:
        return kRepeat;
    }
}

}

gltf::Sampler SamplerFromRw(uint32_t filterAddressing) {
    gltf::Sampler sampler;
    const uint32_t filter = filterAddressing & 0xFF;
    // A mode without a glTF sampler (0, past 6) is shown linear; the texture
    // hint keeps the stored mode (texture_hints.cpp).
    sampler.magFilter = game::kGltfLinear;
    sampler.minFilter = game::kGltfLinearMipmapLinear;
    for (const game::FilterSampling& mode : game::kFilterSamplings) {
        if (mode.mode == filter) {
            sampler.magFilter = mode.point ? game::kGltfNearest : game::kGltfLinear;
            sampler.minFilter = mode.gltfMinFilter;
        }
    }
    sampler.wrapS = WrapFromRw((filterAddressing >> 8) & 0xF);
    sampler.wrapT = WrapFromRw((filterAddressing >> 12) & 0xF);
    return sampler;
}

TextureBinder::TextureBinder(gltf::Document& target, const TextureDictionary& sharedTextures,
                             const TextureDictionary& modelTextures, std::string sharedUri)
    : document(target), shared(sharedTextures), model(modelTextures),
      sharedUriPrefix(std::move(sharedUri)) {}

const TextureImage* TextureBinder::Resolve(const std::string& name) const {
    const TextureImage* texture = shared.Find(name);
    return texture != nullptr ? texture : model.Find(name);
}

bool TextureBinder::IsShared(const std::string& name) const {
    return shared.Find(name) != nullptr;
}

void TextureBinder::SetSharedUri(const std::string& name, const std::string& uri) {
    sharedUris[ToLowerAscii(name)] = uri;
}

std::string TextureBinder::SharedUri(const TextureImage& texture) const {
    const auto found = sharedUris.find(ToLowerAscii(texture.name));
    return vfs::EncodeUri(found != sharedUris.end() ? found->second
                                                    : sharedUriPrefix + texture.name + ".png");
}

int TextureBinder::SamplerFor(uint32_t filterAddressing) {
    const gltf::Sampler sampler = SamplerFromRw(filterAddressing);
    const std::string key = std::to_string(sampler.magFilter) + "/" +
                            std::to_string(sampler.minFilter) + "/" +
                            std::to_string(sampler.wrapS) + "/" + std::to_string(sampler.wrapT);
    const auto found = samplers.find(key);
    if (found != samplers.end()) {
        return found->second;
    }
    document.samplers.push_back(sampler);
    const int index = static_cast<int>(document.samplers.size() - 1);
    samplers.emplace(key, index);
    return index;
}

int TextureBinder::ImageFor(const TextureImage& texture, bool isShared, std::string& error) {
    const std::string key = ToLowerAscii(texture.name);
    const auto found = images.find(key);
    if (found != images.end()) {
        return found->second;
    }
    const int index = AddImage(texture, isShared, error);
    if (index >= 0) {
        images.emplace(key, index);
    }
    return index;
}

bool TextureBinder::EmbedUnused(const TextureImage& texture, std::string& error) {
    return AddImage(texture, false, error) >= 0;
}

int TextureBinder::AddImage(const TextureImage& texture, bool isShared, std::string& error) {
    gltf::Image image;
    image.name = texture.name;
    gltf::Image dds;
    dds.name = texture.name + ".dds";
    dds.isDds = true;
    if (isShared) {
        image.uri = SharedUri(texture);
        // The file WriteTextureFiles writes next to the shared PNG.
        texture::BlockImage blocks;
        if (NativeBlockImage(texture, blocks) && image.uri.size() > 4) {
            dds.uri = image.uri.substr(0, image.uri.size() - 4) + ".dds";
        }
    } else {
        std::vector<uint8_t> png;
        std::vector<uint8_t> bytes;
        if (!EncodePng(texture, png, error) || !ContentDds(texture, png, bytes, error)) {
            return -1;
        }
        image.bufferView = document.AddBufferView(png.data(), png.size());
        if (!bytes.empty()) {
            dds.bufferView = document.AddBufferView(bytes.data(), bytes.size());
        }
    }
    document.images.push_back(image);
    const int index = static_cast<int>(document.images.size() - 1);
    if (!dds.uri.empty() || dds.bufferView >= 0) {
        document.images.push_back(dds);
        document.images[static_cast<size_t>(index)].dds =
            static_cast<int>(document.images.size() - 1);
    }
    return index;
}

int TextureBinder::TextureOf(const TextureImage& texture, bool isShared, std::string& error) {
    const std::string key = ToLowerAscii(texture.name);
    const auto found = textures.find(key);
    if (found != textures.end()) {
        return found->second;
    }
    const int image = ImageFor(texture, isShared, error);
    if (image < 0) {
        return -1;
    }
    document.textures.push_back(gltf::Texture{image, SamplerFor(texture.filterAddressing)});
    const int index = static_cast<int>(document.textures.size() - 1);
    textures.emplace(key, index);
    return index;
}

int TextureBinder::TextureFor(const std::string& name, std::string& error) {
    const TextureImage* texture = Resolve(name);
    return texture != nullptr ? TextureOf(*texture, IsShared(name), error) : -1;
}

int TextureBinder::EmbeddedTexture(const TextureImage& texture, std::string& error) {
    return TextureOf(texture, false, error);
}

bool TextureBinder::ReferenceFor(const std::string& name, std::string& reference,
                                 std::string& error) {
    const TextureImage* texture = Resolve(name);
    if (texture == nullptr) {
        error = "texture " + name + " is in no dictionary the model uses";
        return false;
    }
    if (IsShared(name)) {
        reference = SharedUri(*texture);
        return true;
    }
    if (ImageFor(*texture, false, error) < 0) {
        return false;
    }
    reference = texture->name;
    return true;
}

std::vector<const TextureImage*> TextureBinder::UnusedModelTextures() const {
    std::vector<const TextureImage*> unused;
    for (const TextureImage& texture : model.textures) {
        const auto found = images.find(ToLowerAscii(texture.name));
        const bool embedded = found != images.end() &&
                              document.images[static_cast<size_t>(found->second)].uri.empty();
        if (!embedded) {
            unused.push_back(&texture);
        }
    }
    return unused;
}

}
