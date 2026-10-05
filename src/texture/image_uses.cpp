#include "texture/image_uses.h"

#include "core/log.h"

#include <cstring>
#include <utility>

namespace texture {
namespace {

uint32_t Address(cgltf_wrap_mode mode) {
    switch (mode) {
    case cgltf_wrap_mode_clamp_to_edge: return game::kAddressClamp;
    case cgltf_wrap_mode_mirrored_repeat: return game::kAddressMirror;
    default: return game::kAddressWrap;
    }
}

// minFilter names the RW filter mode that samples the same way
// (game::kFilterSamplings); without it magFilter NEAREST is point sampling,
// anything else linear.
Sampling FromSampler(const cgltf_sampler* sampler) {
    Sampling sampling;
    if (!sampler) {
        return sampling;
    }
    for (const game::FilterSampling& mode : game::kFilterSamplings) {
        sampling.filter = static_cast<int>(sampler->min_filter) == mode.gltfMinFilter
                              ? mode.mode
                              : sampling.filter;
    }
    sampling.point = sampler->mag_filter == cgltf_filter_type_nearest;
    sampling.addressU = Address(sampler->wrap_s);
    sampling.addressV = Address(sampler->wrap_t);
    return sampling;
}

void NoteUse(std::vector<ImageUse>& uses, size_t image, const cgltf_sampler* sampler,
             const model::TextureHint& hint) {
    ImageUse& use = uses[image];
    if (!use.used) {
        use = {true, HintedSampling(sampler, hint), hint};
        return;
    }
    if (ContentOf(hint) != ContentOf(use.hint)) {
        core::Log("image %u: used as two of colour, data and normal map; the first use decides",
                  static_cast<unsigned>(image));
    }
    if (hint.explicitCompression && !use.hint.explicitCompression) {
        use.hint.compression = hint.compression;
        use.hint.explicitCompression = true;
    } else if (hint.explicitCompression && hint.compression != use.hint.compression) {
        core::Log("image %u: materials hint %s and %s; %s used", static_cast<unsigned>(image),
                  use.hint.compression.c_str(), hint.compression.c_str(),
                  use.hint.compression.c_str());
    }
}

}  // namespace

TextureContent ContentOf(const model::TextureHint& hint) {
    return hint.normalMap ? TextureContent::kNormal
           : hint.data    ? TextureContent::kData
                          : TextureContent::kColour;
}

std::vector<ExtrasTexture> ExtrasTextures(const model::MaterialExtras& extras) {
    return {{&extras.envMap.texture, &extras.hints.envMap},
            {&extras.specularMap.texture, &extras.hints.specular},
            {&extras.dualTexture.texture, &extras.hints.dualTexture},
            {&extras.bumpMap.texture, &extras.hints.bumpMap},
            {&extras.bumpMap.bumpedTexture, &extras.hints.bumpedTexture}};
}

Sampling HintedSampling(const cgltf_sampler* sampler, const model::TextureHint& hint) {
    Sampling sampling = FromSampler(sampler);
    if (hint.filterMode >= 0) {
        sampling.filter = static_cast<uint32_t>(hint.filterMode);
        sampling.exact = true;
    }
    sampling.addressU = hint.addressU >= 0 ? static_cast<uint32_t>(hint.addressU)
                                           : sampling.addressU;
    sampling.addressV = hint.addressV >= 0 ? static_cast<uint32_t>(hint.addressV)
                                           : sampling.addressV;
    return sampling;
}

int ImageByName(const model::GltfDocument& document, const std::string& reference) {
    const cgltf_data& data = document.data();
    const std::string name = model::TextureRefName(reference);
    for (cgltf_size i = 0; i < data.images_count && !name.empty(); ++i) {
        if (!document.IsDds(&data.images[i]) &&
            _stricmp(model::ImageTextureName(&data.images[i]).c_str(), name.c_str()) == 0) {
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
        const model::TextureHints& hints = extras.hints;
        const std::pair<const cgltf_texture_view*, const model::TextureHint*> views[] = {
            {&material.pbr_metallic_roughness.base_color_texture, &hints.baseColor},
            {&material.pbr_metallic_roughness.metallic_roughness_texture,
             &hints.metallicRoughness},
            {&material.normal_texture, &hints.normal},
            {&material.occlusion_texture, &hints.occlusion},
            {&material.emissive_texture, &hints.emissive},
        };
        for (const auto& [view, hint] : views) {
            const cgltf_texture* texture = view->texture;
            if (texture && texture->image && !document.IsDds(texture->image)) {
                NoteUse(uses, cgltf_image_index(&data, texture->image), texture->sampler, *hint);
            }
        }
        for (const auto& [reference, hint] : ExtrasTextures(extras)) {
            const int image = ImageByName(document, *reference);
            if (image >= 0) {
                NoteUse(uses, static_cast<size_t>(image), nullptr, *hint);
            }
        }
    }
    return uses;
}

}  // namespace texture
