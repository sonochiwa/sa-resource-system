#include "converter/verify/glb_parts.h"

#include "converter/ascii_text.h"
#include "converter/convert/texture_library.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_reader.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <map>
#include <set>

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

struct ImageSource {
    const cgltf_image* image = nullptr;
    const cgltf_sampler* sampler = nullptr;
    bool sampled = false;
};

bool LoadPixels(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                const ImageSource& source, const std::string& uri, TextureState& texture,
                std::string& error) {
    std::vector<uint8_t> png;
    if (source.image != nullptr && source.image->buffer_view != nullptr) {
        png = glb.ImageBytes(static_cast<size_t>(source.image - glb.Data()->images));
    } else if (!ReadFileBytes(glbPath.parent_path() / std::filesystem::u8path(uri), png, error)) {
        return false;
    }
    return convert::DecodePng(png, texture.width, texture.height, texture.rgba, texture.alpha,
                              error);
}

}

// magFilter NEAREST is point sampling, anything else linear; mipmaps are on
// (format.md 3.8).
uint32_t LoaderFilter(const cgltf_sampler* sampler) {
    constexpr uint32_t kMipNearest = 3;
    constexpr uint32_t kLinearMipLinear = 6;
    if (sampler == nullptr) {
        return kLinearMipLinear | 1 << 8 | 1 << 12;
    }
    const bool point = sampler->mag_filter == cgltf_filter_type_nearest;
    return (point ? kMipNearest : kLinearMipLinear) | Addressing(sampler->wrap_s) << 8 |
           Addressing(sampler->wrap_t) << 12;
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

void ReadTextures(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                  const std::vector<GeometryState>& geometries,
                  std::vector<TextureState>& textures, std::vector<std::string>& problems) {
    const cgltf_data* data = glb.Data();
    std::map<std::string, ImageSource> sources;
    for (size_t i = 0; i < data->images_count; ++i) {
        sources[ToLowerAscii(ImageTextureName(&data->images[i]))].image = &data->images[i];
    }
    for (size_t i = 0; i < data->textures_count; ++i) {
        const cgltf_texture& texture = data->textures[i];
        if (texture.image != nullptr) {
            ImageSource& source = sources[ToLowerAscii(ImageTextureName(texture.image))];
            source.sampler = texture.sampler;
        }
    }
    std::map<std::string, std::string> names;
    for (const GeometryState& geometry : geometries) {
        for (const MaterialState& material : geometry.materials) {
            if (!material.texture.empty()) {
                sources[ToLowerAscii(material.texture)].sampled = true;
            }
            for (const std::string* name :
                 {&material.texture, &material.envTexture, &material.specularTexture}) {
                if (!name->empty()) {
                    names.emplace(ToLowerAscii(*name), *name);
                }
            }
        }
    }
    for (const auto& [key, name] : names) {
        ImageSource& source = sources[key];
        TextureState texture;
        texture.name = name;
        texture.sampled = source.sampled;
        texture.filterAddressing = source.sampled ? LoaderFilter(source.sampler) : 0;
        const std::string uri = source.image != nullptr && source.image->uri != nullptr
                                    ? std::string(source.image->uri)
                                    : convert::kSharedVehicleTextureUri + name + ".png";
        std::string error;
        if (!LoadPixels(glb, glbPath, source, uri, texture, error)) {
            problems.push_back("texture " + name + ": " + error);
        }
        textures.push_back(std::move(texture));
    }
}

void ReadPaintjobs(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                   std::vector<TextureState>& paintjobs, std::vector<std::string>& problems) {
    const cgltf_data* data = glb.Data();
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
            const std::string uri = image->uri != nullptr ? image->uri : "";
            if (!LoadPixels(glb, glbPath, ImageSource{image, nullptr, false}, uri, texture,
                            error)) {
                problems.push_back("paintjob " + texture.name + ": " + error);
            }
        }
        paintjobs.push_back(std::move(texture));
    }
}

}
