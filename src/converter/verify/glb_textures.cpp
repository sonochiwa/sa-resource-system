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

// glTF min filters as rwFILTER* modes; magFilter decides when no min filter is given.
uint32_t FilterMode(const cgltf_sampler* sampler) {
    switch (sampler->min_filter) {
    case cgltf_filter_type_nearest:
        return 1;
    case cgltf_filter_type_linear:
        return 2;
    case cgltf_filter_type_nearest_mipmap_nearest:
        return 3;
    case cgltf_filter_type_nearest_mipmap_linear:
        return 4;
    case cgltf_filter_type_linear_mipmap_nearest:
        return 5;
    case cgltf_filter_type_linear_mipmap_linear:
        return 6;
    default:
        return sampler->mag_filter == cgltf_filter_type_nearest ? 1 : 2;
    }
}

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

uint32_t FilterAddressing(const cgltf_sampler* sampler) {
    if (sampler == nullptr) {
        return 0;
    }
    return FilterMode(sampler) | Addressing(sampler->wrap_s) << 8 |
           Addressing(sampler->wrap_t) << 12;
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
        texture.filterAddressing = FilterAddressing(source.sampler);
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

}
