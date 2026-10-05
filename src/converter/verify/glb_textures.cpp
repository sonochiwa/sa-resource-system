#include "converter/verify/glb_parts.h"

#include "converter/ascii_text.h"
#include "converter/convert/texture_library.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_reader.h"
#include "game/texture_types.h"
#include "model/gltf_document.h"
#include "texture/cache_key.h"
#include "texture/dds_file.h"
#include "texture/texture_settings.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <map>
#include <set>
#include <system_error>
#include <utility>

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

// Texture hints of one slot (format.md 13.2); -1 for the RW values a slot
// does not carry.
struct Hint {
    std::string compression = "auto";
    bool explicitCompression = false;
    bool mipmaps = true;
    int filterMode = -1;
    int addressU = -1;
    int addressV = -1;
};

struct ImageSource {
    const cgltf_image* image = nullptr;
    // The DDS image MSFT_texture_dds names for the image (format.md 13.1).
    const cgltf_image* dds = nullptr;
    // The file an extras reference names by uri (object textures shared from a
    // dictionary's folder) when no image of the glb holds the texture.
    std::string uri;
    const cgltf_sampler* sampler = nullptr;
    bool used = false;
    Hint hint;
};

// An image file and the DDS the loader reads with it.
struct ImageFiles {
    std::vector<uint8_t> file;
    std::vector<uint8_t> dds;
    bool hasDds = false;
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
    hint.filterMode = static_cast<int>(value->NumberOr("filterMode", -1));
    hint.addressU = static_cast<int>(value->NumberOr("addressU", -1));
    hint.addressV = static_cast<int>(value->NumberOr("addressV", -1));
    return hint;
}

// The loader's filter and addressing of a texture: the sampler's, with the
// RW values the hint carries in their place.
uint32_t HintedFilter(const cgltf_sampler* sampler, const Hint& hint) {
    const uint32_t word = LoaderFilter(sampler, hint.mipmaps);
    const uint32_t filter = hint.filterMode >= 0 ? static_cast<uint32_t>(hint.filterMode) & 0xFF
                                                 : word & 0xFF;
    const uint32_t u = hint.addressU >= 0 ? static_cast<uint32_t>(hint.addressU) & 0xF
                                          : word >> 8 & 0xF;
    const uint32_t v = hint.addressV >= 0 ? static_cast<uint32_t>(hint.addressV) & 0xF
                                          : word >> 12 & 0xF;
    return filter | u << 8 | v << 12;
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
    const std::vector<int> dds = model::DdsImages(*data);
    std::set<int> ddsImages(dds.begin(), dds.end());
    for (size_t i = 0; i < data->images_count; ++i) {
        if (ddsImages.count(static_cast<int>(i)) == 0) {
            ImageSource& source = sources[ToLowerAscii(ImageTextureName(&data->images[i]))];
            source.image = &data->images[i];
            source.dds = dds[i] >= 0 ? &data->images[dds[i]] : nullptr;
        }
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
        const auto find = [&](const char* key) {
            return gtasa != nullptr ? gtasa->Find(key) : nullptr;
        };
        const struct {
            const JsonValue* slot;
            const char* key;
            const char* hint;
        } slots[] = {{find("envMap"), "texture", "envMap"},
                     {find("specular"), "texture", "specular"},
                     {find("dualTexture"), "texture", "dualTexture"},
                     {find("bumpMap"), "texture", "bumpMap"},
                     {find("bumpMap"), "bumpedTexture", "bumpedTexture"}};
        for (const auto& [slot, key, name] : slots) {
            const std::string reference = slot != nullptr ? slot->StringOr(key, "") : "";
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

// The DDS next to a PNG file: the same path ending in .dds.
std::filesystem::path SiblingDds(const std::filesystem::path& png) {
    std::filesystem::path dds = png;
    return ToLowerAscii(PathToUtf8(png.extension())) == ".png" ? dds.replace_extension(".dds")
                                                              : std::filesystem::path();
}

// The image file and its DDS as the loader reads them (format.md 13.1): the
// DDS the image's texture names, else for a PNG file the one next to it.
bool ReadImageFiles(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                    const ImageSource& source, const std::string& uri, ImageFiles& files,
                    std::string& error) {
    if (!ReadImageFile(glb, glbPath, source.image, uri, files.file, error)) {
        return false;
    }
    std::string ignored;
    if (source.dds != nullptr) {
        const std::string ddsUri = source.dds->uri != nullptr ? source.dds->uri : "";
        files.hasDds = ReadImageFile(glb, glbPath, source.dds, ddsUri, files.dds, ignored);
    } else if (source.image == nullptr || source.image->buffer_view == nullptr) {
        const std::filesystem::path dds =
            SiblingDds(glbPath.parent_path() / std::filesystem::u8path(uri));
        std::error_code code;
        files.hasDds = !dds.empty() && std::filesystem::exists(dds, code) &&
                       ReadFileBytes(dds, files.dds, ignored);
    }
    return true;
}

size_t FullChain(uint32_t width, uint32_t height) {
    size_t levels = 1;
    for (; width > 1 || height > 1; ++levels) {
        width = width > 1 ? width / 2 : 1;
        height = height > 1 ? height / 2 : 1;
    }
    return levels;
}

// The raster the loader builds from an image file with an empty texture
// cache: the DXT raster of the DDS that stands for the file, else the
// compressed or uncompressed raster the hints ask for (format.md 13.1, 13.2).
void LoaderRaster(const ImageFiles& files, const Hint& hint, TextureState& texture) {
    std::string compression = hint.compression;
    if (compression == "auto") {
        compression = texture.alpha ? "bc3" : "bc1";
    }
    texture::BlockImage blocks;
    const bool compressed = texture::BlockFormatOf(compression, blocks.format);
    const std::string hash = texture::ContentHash(files.file.data(), files.file.size());
    if (compressed && files.hasDds &&
        texture::FitDds(files.dds, files.file, hash, blocks.format, hint.mipmaps, blocks) ==
            texture::DdsFit::kUsable) {
        texture.rasterFormat = texture::DxtRasterFormat(blocks);
        texture.levels = blocks.levels.size();
        texture.blocks = std::move(blocks.levels);
        return;
    }
    if (!compressed || texture.width % 4 != 0 || texture.height % 4 != 0) {
        texture.rasterFormat = (texture.alpha ? kRasterFormat8888 : kRasterFormat888) |
                               (hint.mipmaps ? kRasterFormatMipmap : 0);
        texture.levels = hint.mipmaps ? FullChain(texture.width, texture.height) : 1;
        return;
    }
    blocks.alpha = blocks.format == texture::BlockFormat::kBc1 && texture.alpha;
    blocks.levels.resize(hint.mipmaps ? FullChain(texture.width, texture.height) : 1);
    texture.rasterFormat = texture::DxtRasterFormat(blocks);
    texture.levels = blocks.levels.size();
}

bool LoadTexture(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                 const ImageSource& source, const std::string& uri, TextureState& texture,
                 std::string& error) {
    ImageFiles files;
    if (!ReadImageFiles(glb, glbPath, source, uri, files, error) ||
        !convert::DecodePng(files.file, texture.width, texture.height, texture.rgba,
                            texture.alpha, error)) {
        return false;
    }
    texture.filterAddressing = HintedFilter(source.sampler, source.hint);
    LoaderRaster(files, source.hint, texture);
    return true;
}

// A textureSettings filter or wrap value as the loader reads it (a name or
// a number, texture::SettingText).
std::string Setting(const JsonValue* settings, const char* key, const char* fallback) {
    const JsonValue* value = settings != nullptr ? settings->Find(key) : nullptr;
    if (value != nullptr && value->IsNumber()) {
        return std::to_string(static_cast<uint32_t>(value->number));
    }
    return value != nullptr && value->IsString() ? value->text : fallback;
}

// The filter and addressing of asset.json textureSettings (format.md 13.3).
uint32_t SettingsFilter(const JsonValue* settings, bool mipmaps) {
    return texture::SettingsFilterAddressing(Setting(settings, "filter", "linear"),
                                             Setting(settings, "wrapU", "repeat"),
                                             Setting(settings, "wrapV", "repeat"), mipmaps);
}

}

void ReadLooseTextures(const std::filesystem::path& directory,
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
    std::vector<std::wstring> pngs;
    for (const auto& entry : std::filesystem::directory_iterator(directory, code)) {
        if (ToLowerAscii(PathToUtf8(entry.path().extension())) == ".png") {
            pngs.push_back(entry.path().filename().wstring());
        }
    }
    // The loader's order (format.md 13.3).
    const std::vector<std::string> listed =
        settings != nullptr ? settings->memberNames : std::vector<std::string>();
    for (const std::wstring& file : texture::LoosePngOrder(pngs, listed)) {
        const std::filesystem::directory_entry entry(directory / file, code);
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
        ImageFiles files;
        if (!ReadFileBytes(entry.path(), files.file, error) ||
            !convert::DecodePng(files.file, texture.width, texture.height, texture.rgba,
                                texture.alpha, error)) {
            problems.push_back("loose texture " + texture.name + ": " + error);
            continue;
        }
        const std::filesystem::path dds = SiblingDds(entry.path());
        files.hasDds = std::filesystem::exists(dds, code) && ReadFileBytes(dds, files.dds, error);
        texture.filterAddressing = SettingsFilter(entrySettings, hint.mipmaps);
        LoaderRaster(files, hint, texture);
        textures.push_back(std::move(texture));
    }
}

// minFilter names the RW filter mode that samples the same way
// (game::kFilterSamplings); without it magFilter NEAREST is point sampling,
// anything else linear, with mip levels when the raster has them (format.md
// 5.8).
uint32_t LoaderFilter(const cgltf_sampler* sampler, bool mipmaps) {
    uint32_t filter = 0;
    for (const game::FilterSampling& mode : game::kFilterSamplings) {
        filter = sampler != nullptr && static_cast<int>(sampler->min_filter) == mode.gltfMinFilter
                     ? mode.mode
                     : filter;
    }
    if (filter == 0) {
        const bool point = sampler != nullptr && sampler->mag_filter == cgltf_filter_type_nearest;
        filter = point ? (mipmaps ? game::kFilterMipNearest : game::kFilterNearest)
                       : (mipmaps ? game::kFilterLinearMipLinear : game::kFilterLinear);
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
        if (!LoadTexture(glb, glbPath, source, uri, texture, error)) {
            problems.push_back("texture " + name + ": " + error);
        }
        textures.push_back(std::move(texture));
    }
}

void ReadPaintjobs(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                   std::vector<TextureState>& paintjobs, std::vector<std::string>& problems) {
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
            if (source.image != image) {
                source.image = image;
                const std::vector<int> dds = model::DdsImages(*data);
                const int link = dds[static_cast<size_t>(image - data->images)];
                source.dds = link >= 0 ? &data->images[link] : nullptr;
            }
            const std::string uri = image->uri != nullptr ? image->uri : "";
            if (!LoadTexture(glb, glbPath, source, uri, texture, error)) {
                problems.push_back("paintjob " + texture.name + ": " + error);
            }
        }
        paintjobs.push_back(std::move(texture));
    }
}

}
