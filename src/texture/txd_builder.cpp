#include "texture/txd_builder.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "game/rw_types.h"
#include "texture/native_txd.h"
#include "texture/texture_cache.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <set>

namespace texture {
namespace {

constexpr size_t kMaxTextureNameLength = 31;
constexpr int kWhiteSize = 4;
constexpr uint8_t kWhite = 255;

// How the materials that use an image sample it and what they hint.
struct ImageUse {
    bool used = false;
    const cgltf_sampler* sampler = nullptr;
    model::TextureHint hint;
};

uint32_t Address(cgltf_wrap_mode mode) {
    switch (mode) {
    case cgltf_wrap_mode_clamp_to_edge: return game::kAddressClamp;
    case cgltf_wrap_mode_mirrored_repeat: return game::kAddressMirror;
    default: return game::kAddressWrap;
    }
}

// minFilter names the RW filter mode one to one; without it magFilter
// NEAREST is point sampling, anything else linear, with mip levels when the
// raster has them (format.md 3.8).
uint32_t FilterMode(const cgltf_sampler* sampler, bool mipmaps) {
    switch (sampler ? sampler->min_filter : cgltf_filter_type_undefined) {
    case cgltf_filter_type_nearest: return game::kFilterNearest;
    case cgltf_filter_type_linear: return game::kFilterLinear;
    case cgltf_filter_type_nearest_mipmap_nearest: return game::kFilterMipNearest;
    case cgltf_filter_type_nearest_mipmap_linear: return game::kFilterMipLinear;
    case cgltf_filter_type_linear_mipmap_nearest: return game::kFilterLinearMipNearest;
    case cgltf_filter_type_linear_mipmap_linear: return game::kFilterLinearMipLinear;
    default: break;
    }
    const bool point = sampler && sampler->mag_filter == cgltf_filter_type_nearest;
    return point ? (mipmaps ? game::kFilterMipNearest : game::kFilterNearest)
                 : (mipmaps ? game::kFilterLinearMipLinear : game::kFilterLinear);
}

uint32_t FilterAddressing(const ImageUse& use) {
    const cgltf_sampler* sampler = use.sampler;
    const uint32_t u = sampler ? Address(sampler->wrap_s) : game::kAddressWrap;
    const uint32_t v = sampler ? Address(sampler->wrap_t) : game::kAddressWrap;
    return FilterMode(sampler, use.hint.mipmaps) | u << 8 | v << 12;
}

// The first material sets the sampler and mipmaps; an explicit compression
// beats auto, and among explicit ones the first material wins (format.md 10.2).
void NoteUse(std::vector<ImageUse>& uses, size_t image, const cgltf_sampler* sampler,
             const model::TextureHint& hint) {
    ImageUse& use = uses[image];
    if (!use.used) {
        use = {true, sampler, hint};
    } else if (hint.explicitCompression && !use.hint.explicitCompression) {
        use.hint.compression = hint.compression;
        use.hint.explicitCompression = true;
    } else if (hint.explicitCompression && hint.compression != use.hint.compression) {
        core::Log("image %u: materials hint %s and %s; %s used", static_cast<unsigned>(image),
                  use.hint.compression.c_str(), hint.compression.c_str(),
                  use.hint.compression.c_str());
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
                    extras.hints.baseColor);
        }
        const int env = ImageByName(data, extras.envMap.texture);
        if (env >= 0) {
            NoteUse(uses, static_cast<size_t>(env), nullptr, extras.hints.envMap);
        }
        const int specular = ImageByName(data, extras.specularMap.texture);
        if (specular >= 0) {
            NoteUse(uses, static_cast<size_t>(specular), nullptr, extras.hints.specular);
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

bool ReadUri(const char* uri, const DictionarySource& source, std::vector<uint8_t>& file) {
    std::wstring path;
    if (!ResolveUri(source, uri, path)) {
        core::Log("image %s: uri missing or outside the content folder", uri);
        return false;
    }
    return core::ReadWholeFile(path, file);
}

bool ReadImageFile(const cgltf_image& image, const DictionarySource& source,
                   std::vector<uint8_t>& file) {
    if (image.buffer_view) {
        const uint8_t* bytes = cgltf_buffer_view_data(image.buffer_view);
        if (bytes) {
            file.assign(bytes, bytes + image.buffer_view->size);
        }
        return bytes != nullptr;
    }
    return ReadUri(image.uri ? image.uri : "", source, file);
}

class Builder {
public:
    Builder(const model::GltfDocument& document, const DictionarySource& source)
        : document_(document), source_(source), uses_(CollectUses(document)) {}

    void AddImages() {
        const cgltf_data& data = document_.data();
        for (cgltf_size i = 0; i < data.images_count; ++i) {
            const std::string name = model::ImageTextureName(&data.images[i]);
            const auto& excluded = source_.excluded;
            if (source_.providedElsewhere(name) ||
                std::find(excluded.begin(), excluded.end(), &data.images[i]) != excluded.end()) {
                continue;
            }
            AddImage(name, data.images[i]);
        }
    }

    void AddImage(const std::string& name, const cgltf_image& image) {
        std::vector<uint8_t> file;
        if (ReadImageFile(image, source_, file)) {
            Add(name, file, uses_[cgltf_image_index(&document_.data(), &image)]);
        }
    }

    void AddCopies() {
        for (const TextureCopy& copy : source_.copies) {
            std::vector<uint8_t> file;
            if (copy.image) {
                AddImage(copy.name, *copy.image);
            } else if (copy.uri.empty()) {
                AddWhite(copy.name);
            } else if (ReadUri(copy.uri.c_str(), source_, file)) {
                Add(copy.name, file, ImageUse{});
            }
        }
    }

    void AddLoosePngs() {
        const std::wstring& directory = source_.glbDirectory;
        for (const std::wstring& name : core::ListFiles(directory, L"*.png")) {
            std::vector<uint8_t> file;
            if (core::ReadWholeFile(directory + L"\\" + name, file)) {
                Add(core::Narrow(name.substr(0, name.size() - 4)), file, ImageUse{});
            }
        }
    }

    std::vector<uint8_t> Finish(const char* what) const {
        core::Log("%s: %u textures, %d from the cache, %d compressed, %d uncompressed", what,
                  static_cast<unsigned>(textures_.size()), counters_.hits, counters_.encoded,
                  counters_.uncompressed);
        return WriteTxd(textures_);
    }

private:
    bool Reserve(const std::string& name) {
        if (name.empty() || name.size() > kMaxTextureNameLength || !names_.insert(name).second) {
            core::Log("texture name %s: empty, too long or duplicate; skipped", name.c_str());
            return false;
        }
        return true;
    }

    void Add(const std::string& name, const std::vector<uint8_t>& file, const ImageUse& use) {
        NativeTexture texture;
        if (!Reserve(name)) {
            return;
        }
        if (!BuildRaster(file, use.hint.compression, use.hint.mipmaps, texture, counters_)) {
            core::Log("texture %s: the image cannot be decoded", name.c_str());
            return;
        }
        texture.name = name;
        texture.filterAddressing = FilterAddressing(use);
        textures_.push_back(std::move(texture));
    }

    void AddWhite(const std::string& name) {
        if (!Reserve(name)) {
            return;
        }
        RgbaImage white;
        white.width = kWhiteSize;
        white.height = kWhiteSize;
        white.pixels.assign(kWhiteSize * kWhiteSize * 4, kWhite);
        NativeTexture texture = UncompressedTexture(white, false);
        texture.name = name;
        texture.filterAddressing = FilterAddressing(ImageUse{});
        textures_.push_back(std::move(texture));
    }

    const model::GltfDocument& document_;
    const DictionarySource& source_;
    std::vector<ImageUse> uses_;
    std::set<std::string> names_;
    std::vector<NativeTexture> textures_;
    CacheCounters counters_;
};

}  // namespace

std::vector<uint8_t> BuildDictionary(const model::GltfDocument& document,
                                     const DictionarySource& source) {
    Builder builder(document, source);
    builder.AddImages();
    builder.AddCopies();
    builder.AddLoosePngs();
    return builder.Finish("model dictionary");
}

std::vector<uint8_t> BuildImageDictionary(const model::GltfDocument& document,
                                          const cgltf_image& image,
                                          const DictionarySource& source) {
    Builder builder(document, source);
    builder.AddImage(model::ImageTextureName(&image), image);
    return builder.Finish("paintjob dictionary");
}

}  // namespace texture
