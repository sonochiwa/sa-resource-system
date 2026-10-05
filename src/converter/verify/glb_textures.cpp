#include "converter/verify/glb_parts.h"

#include "converter/ascii_text.h"
#include "converter/convert/texture_library.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/gltf/glb_reader.h"
#include "converter/verify/glb_image_files.h"
#include "game/texture_types.h"
#include "model/gltf_document.h"
#include "texture/texture_settings.h"
#include "vfs/logical_path.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <map>
#include <set>
#include <system_error>
#include <utility>

namespace verify {

namespace {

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
        // Of two images of one name (a named clump's uri image of a shared
        // vehicle texture and its own texture of that name, which no material
        // samples) the materials name the first.
        ImageSource& source = sources[ToLowerAscii(model::ImageTextureName(&data->images[i]))];
        if (ddsImages.count(static_cast<int>(i)) == 0 && source.image == nullptr) {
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
            ImageSource& source = sources[ToLowerAscii(model::ImageTextureName(texture->image))];
            NoteUse(source, texture->sampler, ReadHint(gtasa, "baseColor"));
            source.slotUse = true;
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
                ImageSource& source = sources[ToLowerAscii(model::TextureRefName(reference))];
                if (model::IsUriReference(reference)) {
                    source.uri = reference;
                }
                NoteUse(source, nullptr, ReadHint(gtasa, name));
            }
        }
    }
    // A uri names its file, not an image that only shares its name
    // (texture::ReferencedImage); the engine finds the name in the
    // dictionaries, so an image a material slot samples still stands for it.
    for (auto& [name, source] : sources) {
        if (!source.uri.empty() && !source.slotUse && source.image != nullptr &&
            !SameFile(source.image->uri, source.uri)) {
            source.image = nullptr;
            source.dds = nullptr;
        }
    }
    return sources;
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

// The filter and addressing of textureSettings (format.md 13.3).
uint32_t SettingsFilter(const JsonValue* settings, bool mipmaps) {
    return texture::SettingsFilterAddressing(Setting(settings, "filter", "linear"),
                                             Setting(settings, "wrapU", "repeat"),
                                             Setting(settings, "wrapV", "repeat"), mipmaps);
}

// The first image of a name that is no DDS, as the loader finds the image an
// extras reference names; -1 for none.
int ImageNamed(const cgltf_data* data, const std::vector<bool>& isDds, const std::string& name) {
    for (size_t i = 0; i < data->images_count; ++i) {
        if (!isDds[i] && SameName(model::ImageTextureName(&data->images[i]), name)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// The image an extras reference names, as texture::ReferencedImage finds it:
// for a name the first image of that name, for a uri the image of that file.
int ReferencedIndex(const cgltf_data* data, const std::vector<bool>& isDds,
                    const std::string& reference) {
    if (!model::IsUriReference(reference)) {
        return ImageNamed(data, isDds, model::TextureRefName(reference));
    }
    for (size_t i = 0; i < data->images_count; ++i) {
        if (!isDds[i] && SameFile(data->images[i].uri, reference)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// Per image, whether a material samples it: a texture slot of the material
// or a texture its extras name (texture::CollectUses).
std::vector<bool> SampledImages(const cgltf_data* data, const std::vector<bool>& isDds) {
    std::vector<bool> sampled(data->images_count, false);
    for (size_t i = 0; i < data->materials_count; ++i) {
        const cgltf_material& material = data->materials[i];
        for (const cgltf_texture_view* view :
             {&material.pbr_metallic_roughness.base_color_texture,
              &material.pbr_metallic_roughness.metallic_roughness_texture,
              &material.normal_texture, &material.occlusion_texture,
              &material.emissive_texture}) {
            if (view->texture != nullptr && view->texture->image != nullptr) {
                sampled[static_cast<size_t>(view->texture->image - data->images)] = true;
            }
        }
        JsonValue storage;
        const JsonValue* gtasa = ReadGtasaExtras(material.extras, storage);
        const auto find = [&](const char* key) {
            return gtasa != nullptr ? gtasa->Find(key) : nullptr;
        };
        const std::pair<const JsonValue*, const char*> references[] = {
            {find("envMap"), "texture"},      {find("specular"), "texture"},
            {find("dualTexture"), "texture"}, {find("bumpMap"), "texture"},
            {find("bumpMap"), "bumpedTexture"}};
        for (const auto& [slot, key] : references) {
            const std::string reference = slot != nullptr ? slot->StringOr(key, "") : "";
            const int image = reference.empty() ? -1 : ReferencedIndex(data, isDds, reference);
            if (image >= 0) {
                sampled[static_cast<size_t>(image)] = true;
            }
        }
    }
    return sampled;
}

}

void ReadUnusedTextures(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                        std::vector<TextureState>& textures, std::vector<std::string>& problems) {
    const cgltf_data* data = glb.Data();
    const std::vector<int> dds = model::DdsImages(*data);
    std::vector<bool> isDds(data->images_count, false);
    for (const int link : dds) {
        if (link >= 0) {
            isDds[static_cast<size_t>(link)] = true;
        }
    }
    const JsonValue* settings = nullptr;
    JsonValue storage;
    for (size_t i = 0; i < data->nodes_count && settings == nullptr; ++i) {
        const JsonValue* gtasa = ReadGtasaExtras(data->nodes[i].extras, storage);
        settings = gtasa != nullptr && gtasa->StringOr("role", "") == "root"
                       ? gtasa->Find("textures")
                       : nullptr;
    }
    const std::vector<bool> sampled = SampledImages(data, isDds);
    // The loader's order (format.md 13.3): the images in file order.
    for (size_t i = 0; i < data->images_count; ++i) {
        if (isDds[i] || sampled[i]) {
            continue;
        }
        TextureState texture;
        texture.name = model::ImageTextureName(&data->images[i]);
        texture.own = true;
        const JsonValue* entry = nullptr;
        for (size_t m = 0; settings != nullptr && m < settings->memberNames.size(); ++m) {
            entry = SameName(settings->memberNames[m], texture.name) ? &settings->memberValues[m]
                                                                      : entry;
        }
        ImageSource source;
        source.image = &data->images[i];
        source.dds = dds[i] >= 0 ? &data->images[dds[i]] : nullptr;
        if (entry != nullptr) {
            source.hint.compression = entry->StringOr("compression", "auto");
            source.hint.mipmaps = entry->BoolOr("mipmaps", true);
        }
        ImageFiles files;
        std::string error;
        const std::string uri = source.image->uri != nullptr ? source.image->uri : "";
        if (!ReadImageFiles(glb, glbPath, source, uri, files, error) ||
            !convert::DecodePng(files.file, texture.width, texture.height, texture.rgba,
                                texture.alpha, error)) {
            problems.push_back("unused texture " + texture.name + ": " + error);
            continue;
        }
        texture.filterAddressing = SettingsFilter(entry, source.hint.mipmaps);
        LoaderRaster(files, source.hint, texture);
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

namespace {

// The shared vehicle texture of a name only an extras reference gives: a
// vehicle glb sits one directory below content, a cutscene model two
// (cutscene/models).
std::string SharedTextureUri(const std::filesystem::path& glbPath, const std::string& name) {
    std::string uri = convert::kSharedVehicleTextureUri + name + ".png";
    for (const char* up : {"", "../"}) {
        const std::string candidate = up + uri;
        std::error_code code;
        if (std::filesystem::exists(glbPath.parent_path() / std::filesystem::u8path(candidate),
                                    code)) {
            return vfs::EncodeUri(candidate);
        }
    }
    return vfs::EncodeUri(uri);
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
            texture.name = model::ImageTextureName(image);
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
