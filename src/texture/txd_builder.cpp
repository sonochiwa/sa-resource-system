#include "texture/txd_builder.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "game/rw_api.h"
#include "texture/image.h"
#include "texture/raster_builder.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <set>
#include <vector>

namespace texture {
namespace {

constexpr size_t kMaxTextureNameLength = 31;
constexpr int kWhiteSize = 4;
constexpr uint8_t kWhite = 255;

// How the first material that uses an image samples it.
struct ImageUse {
    bool used = false;
    const cgltf_sampler* sampler = nullptr;
    bool mipmaps = true;
};

uint32_t Address(cgltf_wrap_mode mode) {
    switch (mode) {
    case cgltf_wrap_mode_clamp_to_edge: return game::kAddressClamp;
    case cgltf_wrap_mode_mirrored_repeat: return game::kAddressMirror;
    default: return game::kAddressWrap;
    }
}

// magFilter NEAREST is point sampling, anything else linear (format.md 3.8).
uint32_t FilterAddressing(const ImageUse& use) {
    const bool point = use.sampler && use.sampler->mag_filter == cgltf_filter_type_nearest;
    const uint32_t filter = point ? (use.mipmaps ? game::kFilterMipNearest : game::kFilterNearest)
                                  : (use.mipmaps ? game::kFilterLinearMipLinear
                                                 : game::kFilterLinear);
    const uint32_t u = use.sampler ? Address(use.sampler->wrap_s) : game::kAddressWrap;
    const uint32_t v = use.sampler ? Address(use.sampler->wrap_t) : game::kAddressWrap;
    return filter | u << 8 | v << 12;
}

void NoteUse(std::vector<ImageUse>& uses, size_t image, const cgltf_sampler* sampler,
             bool mipmaps) {
    if (!uses[image].used) {
        uses[image] = {true, sampler, mipmaps};
    }
}

// The image an extras texture reference names, or -1.
int ImageByName(const cgltf_data& data, const std::string& reference) {
    const std::string name = model::TextureRefName(reference);
    for (cgltf_size i = 0; i < data.images_count && !name.empty(); ++i) {
        if (_stricmp(model::ImageTextureName(&data.images[i]).c_str(), name.c_str()) == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::vector<ImageUse> CollectUses(const model::GltfDocument& document) {
    const cgltf_data& data = document.data();
    std::vector<ImageUse> uses(data.images_count);
    for (cgltf_size i = 0; i < data.materials_count; ++i) {
        const cgltf_material& material = data.materials[i];
        const model::MaterialExtras& extras = document.Material(&material);
        const cgltf_texture* texture = material.pbr_metallic_roughness.base_color_texture.texture;
        if (texture && texture->image) {
            NoteUse(uses, cgltf_image_index(&data, texture->image), texture->sampler,
                    extras.hints.baseColorMipmaps);
        }
        const int env = ImageByName(data, extras.envMap.texture);
        if (env >= 0) {
            NoteUse(uses, static_cast<size_t>(env), nullptr, extras.hints.envMapMipmaps);
        }
        const int specular = ImageByName(data, extras.specularMap.texture);
        if (specular >= 0) {
            NoteUse(uses, static_cast<size_t>(specular), nullptr, extras.hints.specularMipmaps);
        }
    }
    return uses;
}

// A uri resolves against the glb's directory and must stay inside the content root.
bool ResolveUri(const DictionarySource& source, const char* uri, std::wstring& path) {
    std::wstring relative = source.glbDirectory + L"\\" + std::wstring(uri, uri + std::strlen(uri));
    for (wchar_t& c : relative) {
        c = c == L'/' ? L'\\' : c;
    }
    wchar_t full[MAX_PATH] = {};
    const DWORD length = GetFullPathNameW(relative.c_str(), MAX_PATH, full, nullptr);
    if (length == 0 || length >= MAX_PATH) {
        return false;
    }
    path.assign(full, length);
    const std::wstring& root = source.contentRoot;
    return path.size() > root.size() && _wcsnicmp(path.c_str(), root.c_str(), root.size()) == 0 &&
           path[root.size()] == L'\\';
}

bool AddTexture(game::RwTexDictionary* dictionary, const std::string& name,
                const RgbaImage& image, const ImageUse& use) {
    game::RwRaster* raster = CreateRaster(image, use.mipmaps);
    if (!raster) {
        return false;
    }
    game::RwTexture* texture = game::RwTextureCreate(raster);
    if (!texture) {
        game::RwRasterDestroy(raster);
        return false;
    }
    game::RwTextureSetName(texture, name.c_str());
    texture->filterAddressing = FilterAddressing(use);
    game::RwTexDictionaryAddTexture(dictionary, texture);
    core::Log("texture %s: %dx%d %s", name.c_str(), image.width, image.height,
              image.alpha ? "8888" : "888");
    return true;
}

class Builder {
public:
    Builder(const model::GltfDocument& document, const DictionarySource& source,
            game::RwTexDictionary* dictionary)
        : document_(document), source_(source), dictionary_(dictionary),
          uses_(CollectUses(document)) {}

    void AddImages() {
        const cgltf_data& data = document_.data();
        for (cgltf_size i = 0; i < data.images_count; ++i) {
            const std::string name = model::ImageTextureName(&data.images[i]);
            const auto& excluded = source_.excluded;
            if (source_.providedElsewhere(name) ||
                std::find(excluded.begin(), excluded.end(), &data.images[i]) != excluded.end()) {
                continue;
            }
            Add(name, &data.images[i], uses_[i]);
        }
    }

    void AddCopies() {
        const cgltf_data& data = document_.data();
        for (const TextureCopy& copy : source_.copies) {
            const ImageUse use =
                copy.image ? uses_[cgltf_image_index(&data, copy.image)] : ImageUse{};
            RgbaImage decoded;
            if (copy.image) {
                Add(copy.name, copy.image, use);
            } else if (copy.uri.empty() || ReadUri(copy.uri.c_str(), source_, decoded)) {
                AddDecoded(copy.name, decoded, use);
            }
        }
    }

    void AddLoosePngs() {
        const std::wstring& directory = source_.glbDirectory;
        for (const std::wstring& file : core::ListFiles(directory, L"*.png")) {
            const std::string name = core::Narrow(file.substr(0, file.size() - 4));
            std::vector<uint8_t> bytes;
            RgbaImage decoded;
            if (!Reserve(name) || !core::ReadWholeFile(directory + L"\\" + file, bytes) ||
                !DecodeImage(bytes.data(), bytes.size(), decoded)) {
                continue;
            }
            AddTexture(dictionary_, name, decoded, ImageUse{});
        }
    }

private:
    bool Reserve(const std::string& name) {
        if (name.empty() || name.size() > kMaxTextureNameLength || !names_.insert(name).second) {
            core::Log("texture name %s: empty, too long or duplicate; skipped", name.c_str());
            return false;
        }
        return true;
    }

    void Add(const std::string& name, const cgltf_image* image, const ImageUse& use) {
        RgbaImage decoded;
        if (ReadImage(*image, source_, decoded)) {
            AddDecoded(name, decoded, use);
        }
    }

    // An empty image stands for a small white texture.
    void AddDecoded(const std::string& name, RgbaImage& decoded, const ImageUse& use) {
        if (decoded.pixels.empty()) {
            decoded.width = kWhiteSize;
            decoded.height = kWhiteSize;
            decoded.pixels.assign(kWhiteSize * kWhiteSize * 4, kWhite);
        }
        if (Reserve(name)) {
            AddTexture(dictionary_, name, decoded, use);
        }
    }

    const model::GltfDocument& document_;
    const DictionarySource& source_;
    game::RwTexDictionary* dictionary_;
    std::vector<ImageUse> uses_;
    std::set<std::string> names_;
};

}  // namespace

bool ReadImage(const cgltf_image& image, const DictionarySource& source, RgbaImage& decoded) {
    if (image.buffer_view) {
        const uint8_t* bytes = cgltf_buffer_view_data(image.buffer_view);
        return bytes && DecodeImage(bytes, image.buffer_view->size, decoded);
    }
    return ReadUri(image.uri ? image.uri : "", source, decoded);
}

bool ReadUri(const char* uri, const DictionarySource& source, RgbaImage& decoded) {
    std::wstring path;
    if (!ResolveUri(source, uri, path)) {
        core::Log("image %s: uri missing or outside the content folder", uri);
        return false;
    }
    std::vector<uint8_t> bytes;
    if (!core::ReadWholeFile(path, bytes)) {
        core::Log("image %s: cannot read %s", uri, core::Narrow(path).c_str());
        return false;
    }
    return DecodeImage(bytes.data(), bytes.size(), decoded);
}

game::RwTexDictionary* BuildImageDictionary(const cgltf_image& image,
                                            const DictionarySource& source) {
    RgbaImage decoded;
    game::RwTexDictionary* dictionary = game::RwTexDictionaryCreate();
    if (dictionary && ReadImage(image, source, decoded)) {
        AddTexture(dictionary, model::ImageTextureName(&image), decoded, ImageUse{});
    }
    return dictionary;
}

game::RwTexDictionary* BuildDictionary(const model::GltfDocument& document,
                                       const DictionarySource& source) {
    game::RwTexDictionary* dictionary = game::RwTexDictionaryCreate();
    if (!dictionary) {
        return nullptr;
    }
    Builder builder(document, source, dictionary);
    builder.AddImages();
    builder.AddCopies();
    builder.AddLoosePngs();
    return dictionary;
}

}  // namespace texture
