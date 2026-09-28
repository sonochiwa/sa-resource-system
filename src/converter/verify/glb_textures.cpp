#include "converter/verify/glb_parts.h"

#include "converter/ascii_text.h"
#include "converter/convert/texture_library.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_reader.h"
#include "texture/cache_key.h"
#include "texture/dds_file.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <map>
#include <utility>
#include <set>
#include <system_error>

namespace verify {

namespace {

constexpr uint32_t kRasterFormat8888 = 0x0500;
constexpr uint32_t kRasterFormat888 = 0x0600;
constexpr uint32_t kRasterFormatMipmap = 0x8000;

uint32_t Addressing(cgltf_wrap_mode wrap) {
    switch (wrap) {
    case cgltf_wrap_mode_mirrored_repeat:
        return 2;
    case cgltf_wrap_mode_clamp_to_edge:
        return 3;
    default:
        return 1;
    }
}

// Texture hints of one slot (format.md 10.2).
struct Hint {
    std::string compression = "auto";
    bool explicitCompression = false;
    bool mipmaps = true;
};

struct ImageSource {
    const cgltf_image* image = nullptr;
    // The file an extras reference names by uri (object textures shared from a
    // dictionary's folder) when no image of the glb holds the texture.
    std::string uri;
    const cgltf_sampler* sampler = nullptr;
    bool used = false;
    Hint hint;
};

Hint ReadHint(const JsonValue* gtasa, const char* slot) {
    Hint hint;
    const JsonValue* hints = gtasa != nullptr ? gtasa->Find("textureHints") : nullptr;
    const JsonValue* value = hints != nullptr ? hints->Find(slot) : nullptr;
    if (value == nullptr) {
        return hint;
    }
    hint.compression = value->StringOr("compression", "auto");
    hint.explicitCompression = hint.compression != "auto";
    hint.mipmaps = value->BoolOr("mipmaps", true);
    return hint;
}

// The first material sets sampler and mipmaps; an explicit compression beats
// auto, and among explicit ones the first material wins.
void NoteUse(ImageSource& source, const cgltf_sampler* sampler, const Hint& hint) {
    if (!source.used) {
        source.used = true;
        source.sampler = sampler;
        source.hint = hint;
    } else if (hint.explicitCompression && !source.hint.explicitCompression) {
        source.hint.compression = hint.compression;
        source.hint.explicitCompression = true;
    }
}

std::map<std::string, ImageSource> CollectSources(const cgltf_data* data) {
    std::map<std::string, ImageSource> sources;
    for (size_t i = 0; i < data->images_count; ++i) {
        sources[ToLowerAscii(ImageTextureName(&data->images[i]))].image = &data->images[i];
    }
    for (size_t i = 0; i < data->materials_count; ++i) {
        const cgltf_material& material = data->materials[i];
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(material.extras, storage);
        const cgltf_texture* texture = material.pbr_metallic_roughness.base_color_texture.texture;
        if (texture != nullptr && texture->image != nullptr) {
            NoteUse(sources[ToLowerAscii(ImageTextureName(texture->image))], texture->sampler,
                    ReadHint(gtasa, "baseColor"));
        }
        const JsonValue* env = gtasa != nullptr ? gtasa->Find("envMap") : nullptr;
        const JsonValue* specular = gtasa != nullptr ? gtasa->Find("specular") : nullptr;
        const std::pair<const JsonValue*, const char*> slots[] = {{env, "envMap"},
                                                                  {specular, "specular"}};
        for (const auto& [slot, name] : slots) {
            const std::string reference = slot != nullptr ? slot->StringOr("texture", "") : "";
            if (!reference.empty()) {
                ImageSource& source = sources[ToLowerAscii(TextureRefName(reference))];
                if (reference.find('/') != std::string::npos) {
                    source.uri = reference;
                }
                NoteUse(source, nullptr, ReadHint(gtasa, name));
            }
        }
    }
    return sources;
}

bool ReadImageFile(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                   const cgltf_image* image, const std::string& uri, std::vector<uint8_t>& file,
                   std::string& error) {
    if (image != nullptr && image->buffer_view != nullptr) {
        file = glb.ImageBytes(static_cast<size_t>(image - glb.Data()->images));
        return true;
    }
    return ReadFileBytes(glbPath.parent_path() / std::filesystem::u8path(uri), file, error);
}

size_t FullChain(uint32_t width, uint32_t height) {
    size_t levels = 1;
    for (; width > 1 || height > 1; ++levels) {
        width = width > 1 ? width / 2 : 1;
        height = height > 1 ? height / 2 : 1;
    }
    return levels;
}

// The raster the loader builds from an image file: the cache entry of its
// content and hints when one exists, else the compressed or uncompressed
// raster the hints ask for (format.md 10.2, 10.3).
void LoaderRaster(const std::vector<uint8_t>& file, const Hint& hint,
                  const std::filesystem::path& textureCache, TextureState& texture) {
    std::string compression = hint.compression;
    if (compression == "auto") {
        compression = texture.alpha ? "bc3" : "bc1";
    }
    texture::BlockImage blocks;
    blocks.format = compression == "bc2"   ? texture::BlockFormat::kBc2
                    : compression == "bc3" ? texture::BlockFormat::kBc3
                                           : texture::BlockFormat::kBc1;
    const bool compressed = compression == "bc1" || compression == "bc2" || compression == "bc3";
    if (!compressed || texture.width % 4 != 0 || texture.height % 4 != 0) {
        texture.rasterFormat = (texture.alpha ? kRasterFormat8888 : kRasterFormat888) |
                               (hint.mipmaps ? kRasterFormatMipmap : 0);
        texture.levels = hint.mipmaps ? FullChain(texture.width, texture.height) : 1;
        return;
    }
    const std::string name = texture::CacheFileName(texture::ContentHash(file.data(), file.size()),
                                                    compression.c_str(), hint.mipmaps);
    std::vector<uint8_t> cached;
    std::string error;
    if (ReadFileBytes(textureCache / std::filesystem::u8path(name), cached, error) &&
        texture::ReadDds(cached.data(), cached.size(), blocks)) {
        texture.rasterFormat = texture::DxtRasterFormat(blocks);
        texture.levels = blocks.levels.size();
        return;
    }
    blocks.alpha = blocks.format == texture::BlockFormat::kBc1 && texture.alpha;
    blocks.levels.resize(hint.mipmaps ? FullChain(texture.width, texture.height) : 1);
    texture.rasterFormat = texture::DxtRasterFormat(blocks);
    texture.levels = blocks.levels.size();
}

bool LoadTexture(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                 const ImageSource& source, const std::string& uri,
                 const std::filesystem::path& textureCache, TextureState& texture,
                 std::string& error) {
    std::vector<uint8_t> file;
    if (!ReadImageFile(glb, glbPath, source.image, uri, file, error) ||
        !convert::DecodePng(file, texture.width, texture.height, texture.rgba, texture.alpha,
                            error)) {
        return false;
    }
    texture.filterAddressing = LoaderFilter(source.sampler, source.hint.mipmaps);
    LoaderRaster(file, source.hint, textureCache, texture);
    return true;
}

// The filter and addressing of asset.json textureSettings (format.md 3.8):
// nearest and linear take the mip mode the raster allows.
uint32_t SettingsFilter(const JsonValue* settings, bool mipmaps) {
    static const char* const kFilters[] = {"nearest",   "linear",           "mipNearest",
                                           "mipLinear", "linearMipNearest", "linearMipLinear"};
    static const char* const kWraps[] = {"repeat", "mirror", "clamp"};
    const std::string filter = settings != nullptr ? settings->StringOr("filter", "linear") : "";
    uint32_t mode = filter == "nearest" ? (mipmaps ? 3 : 1) : (mipmaps ? 6 : 2);
    for (uint32_t i = 3; i <= 6; ++i) {
        mode = filter == kFilters[i - 1] ? i : mode;
    }
    uint32_t result = mode;
    for (const auto& [key, shift] : {std::pair<const char*, int>{"wrapU", 8}, {"wrapV", 12}}) {
        const std::string wrap = settings != nullptr ? settings->StringOr(key, "repeat") : "";
        uint32_t address = 1;
        for (uint32_t i = 1; i <= 3; ++i) {
            address = wrap == kWraps[i - 1] ? i : address;
        }
        result |= address << shift;
    }
    return result;
}

}

void ReadLooseTextures(const std::filesystem::path& directory,
                       const std::filesystem::path& textureCache,
                       std::vector<TextureState>& textures, std::vector<std::string>& problems) {
    JsonValue manifest;
    std::vector<uint8_t> text;
    std::string error;
    if (ReadFileBytes(directory / "asset.json", text, error) &&
        !ParseJson(std::string(text.begin(), text.end()), manifest, error)) {
        problems.push_back("asset.json: " + error);
    }
    const JsonValue* settings = manifest.Find("textures");
    std::error_code code;
    for (const auto& entry : std::filesystem::directory_iterator(directory, code)) {
        if (ToLowerAscii(PathToUtf8(entry.path().extension())) != ".png") {
            continue;
        }
        TextureState texture;
        texture.name = PathToUtf8(entry.path().stem());
        texture.own = true;
        const JsonValue* entrySettings =
            settings != nullptr ? settings->Find(texture.name) : nullptr;
        Hint hint;
        if (entrySettings != nullptr) {
            hint.compression = entrySettings->StringOr("compression", "auto");
            hint.mipmaps = entrySettings->BoolOr("mipmaps", true);
        }
        std::vector<uint8_t> file;
        if (!ReadFileBytes(entry.path(), file, error) ||
            !convert::DecodePng(file, texture.width, texture.height, texture.rgba, texture.alpha,
                                error)) {
            problems.push_back("loose texture " + texture.name + ": " + error);
            continue;
        }
        texture.filterAddressing = SettingsFilter(entrySettings, hint.mipmaps);
        LoaderRaster(file, hint, textureCache, texture);
        textures.push_back(std::move(texture));
    }
}

// minFilter names the RW filter mode one to one; without it magFilter NEAREST
// is point sampling, anything else linear, with mip levels when the raster
// has them (format.md 3.8).
uint32_t LoaderFilter(const cgltf_sampler* sampler, bool mipmaps) {
    uint32_t filter = 0;
    switch (sampler != nullptr ? sampler->min_filter : cgltf_filter_type_undefined) {
    case cgltf_filter_type_nearest: filter = 1; break;
    case cgltf_filter_type_linear: filter = 2; break;
    case cgltf_filter_type_nearest_mipmap_nearest: filter = 3; break;
    case cgltf_filter_type_nearest_mipmap_linear: filter = 4; break;
    case cgltf_filter_type_linear_mipmap_nearest: filter = 5; break;
    case cgltf_filter_type_linear_mipmap_linear: filter = 6; break;
    default: {
        const bool point = sampler != nullptr && sampler->mag_filter == cgltf_filter_type_nearest;
        filter = point ? (mipmaps ? 3 : 1) : (mipmaps ? 6 : 2);
    }
    }
    const uint32_t u = sampler != nullptr ? Addressing(sampler->wrap_s) : 1;
    const uint32_t v = sampler != nullptr ? Addressing(sampler->wrap_t) : 1;
    return filter | u << 8 | v << 12;
}

std::string StripBlenderSuffix(const std::string& name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot + 4 != name.size()) {
        return name;
    }
    for (size_t i = dot + 1; i < name.size(); ++i) {
        if (name[i] < '0' || name[i] > '9') {
            return name;
        }
    }
    return name.substr(0, dot);
}

std::string TextureRefName(const std::string& reference) {
    const std::string lower = ToLowerAscii(reference);
    const bool uri = lower.find('/') != std::string::npos ||
                     (lower.size() > 4 && lower.compare(lower.size() - 4, 4, ".png") == 0);
    if (!uri) {
        return StripBlenderSuffix(reference);
    }
    std::string stem = reference.substr(reference.find_last_of('/') + 1);
    const size_t dot = stem.rfind('.');
    return dot == std::string::npos ? stem : stem.substr(0, dot);
}

std::string ImageTextureName(const cgltf_image* image) {
    if (image->name != nullptr && image->name[0] != '\0') {
        return StripBlenderSuffix(image->name);
    }
    return image->uri != nullptr ? TextureRefName(image->uri) : std::string();
}

namespace {

// The shared vehicle texture of a name only an extras reference gives: a
// vehicle glb sits two directories below content/base, a cutscene model
// three (cutscene/models/<name>).
std::string SharedTextureUri(const std::filesystem::path& glbPath, const std::string& name) {
    std::string uri = convert::kSharedVehicleTextureUri + name + ".png";
    for (const char* up : {"", "../"}) {
        const std::string candidate = up + uri;
        std::error_code code;
        if (std::filesystem::exists(glbPath.parent_path() / std::filesystem::u8path(candidate),
                                    code)) {
            return candidate;
        }
    }
    return uri;
}

}

void ReadTextures(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                  const std::filesystem::path& textureCache,
                  const std::vector<GeometryState>& geometries,
                  std::vector<TextureState>& textures, std::vector<std::string>& problems) {
    std::map<std::string, ImageSource> sources = CollectSources(glb.Data());
    std::map<std::string, std::string> names;
    for (const GeometryState& geometry : geometries) {
        for (const MaterialState& material : geometry.materials) {
            for (const std::string* name :
                 {&material.texture, &material.envTexture, &material.specularTexture}) {
                if (!name->empty()) {
                    names.emplace(ToLowerAscii(*name), *name);
                }
            }
        }
    }
    const std::string sharedDirectory = ToLowerAscii(convert::kSharedVehicleTexturesDir) + "/";
    for (const auto& [key, name] : names) {
        const ImageSource& source = sources[key];
        TextureState texture;
        texture.name = name;
        const std::string uri = source.image != nullptr && source.image->uri != nullptr
                                    ? std::string(source.image->uri)
                                    : !source.uri.empty() ? source.uri
                                    : SharedTextureUri(glbPath, name);
        texture.own = (source.image != nullptr && source.image->buffer_view != nullptr) ||
                      ToLowerAscii(uri).find(sharedDirectory) == std::string::npos;
        std::string error;
        if (!LoadTexture(glb, glbPath, source, uri, textureCache, texture, error)) {
            problems.push_back("texture " + name + ": " + error);
        }
        textures.push_back(std::move(texture));
    }
}

void ReadPaintjobs(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                   const std::filesystem::path& textureCache, std::vector<TextureState>& paintjobs,
                   std::vector<std::string>& problems) {
    const cgltf_data* data = glb.Data();
    const std::map<std::string, ImageSource> sources = CollectSources(data);
    for (size_t variant = 0; variant < data->variants_count; ++variant) {
        const cgltf_image* image = nullptr;
        for (size_t m = 0; m < data->meshes_count && image == nullptr; ++m) {
            const cgltf_mesh& mesh = data->meshes[m];
            for (size_t p = 0; p < mesh.primitives_count && image == nullptr; ++p) {
                const cgltf_primitive& primitive = mesh.primitives[p];
                for (size_t k = 0; k < primitive.mappings_count; ++k) {
                    const cgltf_texture* texture =
                        primitive.mappings[k].material->pbr_metallic_roughness.base_color_texture
                            .texture;
                    if (primitive.mappings[k].variant == variant && texture != nullptr) {
                        image = texture->image;
                    }
                }
            }
        }
        TextureState texture;
        std::string error;
        if (image == nullptr) {
            problems.push_back("variant " + std::to_string(variant) + " maps no texture");
        } else {
            texture.name = ImageTextureName(image);
            texture.own = true;
            const auto found = sources.find(ToLowerAscii(texture.name));
            ImageSource source = found != sources.end() ? found->second : ImageSource{};
            source.image = image;
            const std::string uri = image->uri != nullptr ? image->uri : "";
            if (!LoadTexture(glb, glbPath, source, uri, textureCache, texture, error)) {
                problems.push_back("paintjob " + texture.name + ": " + error);
            }
        }
        paintjobs.push_back(std::move(texture));
    }
}

}
