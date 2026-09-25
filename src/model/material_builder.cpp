#include "model/material_builder.h"

#include "core/log.h"
#include "game/game_api.h"
#include "game/rw_api.h"

#include <cmath>
#include <cstring>

namespace model {
namespace {

// Layout the reflection material plugin (0x253F2FC) streams: env UV scale,
// env UV translation scale, shininess and a texture pointer the game fills
// in from the MatFX env map.
struct ReflectionStream {
    float scale[2];
    float transScale[2];
    float shininess;
    uint32_t texture;
};
static_assert(sizeof(ReflectionStream) == 24);

// Layout the specular material plugin (0x253F2F6) streams.
struct SpecularStream {
    float specularity;
    char textureName[24];
};
static_assert(sizeof(SpecularStream) == 28);

uint8_t ToByte(float value) {
    const float clamped = value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
    return static_cast<uint8_t>(std::lround(clamped * 255.0f));
}

uint32_t Filter(cgltf_filter_type minFilter, cgltf_filter_type magFilter) {
    switch (minFilter) {
    case cgltf_filter_type_nearest: return game::kFilterNearest;
    case cgltf_filter_type_linear: return game::kFilterLinear;
    case cgltf_filter_type_nearest_mipmap_nearest: return game::kFilterMipNearest;
    case cgltf_filter_type_linear_mipmap_nearest: return game::kFilterLinearMipNearest;
    case cgltf_filter_type_nearest_mipmap_linear: return game::kFilterMipLinear;
    case cgltf_filter_type_linear_mipmap_linear: return game::kFilterLinearMipLinear;
    default:
        return magFilter == cgltf_filter_type_nearest ? game::kFilterNearest
                                                      : game::kFilterLinearMipLinear;
    }
}

uint32_t Address(cgltf_wrap_mode mode) {
    switch (mode) {
    case cgltf_wrap_mode_clamp_to_edge: return game::kAddressClamp;
    case cgltf_wrap_mode_mirrored_repeat: return game::kAddressMirror;
    default: return game::kAddressWrap;
    }
}

void AttachEnvMap(game::RpMaterial* material, const EnvMapExtras& env) {
    const std::string name = TextureRefName(env.texture);
    game::RwTexture* texture = game::RwTextureRead(name.c_str(), nullptr);
    if (!texture) {
        core::Log("env map texture %s not found", name.c_str());
        return;
    }
    game::RpMatFXMaterialSetEffects(material, game::kMatFxEnvMap);
    game::RpMatFXMaterialSetupEnvMap(material, texture, nullptr, env.frameBufferAlpha ? 1 : 0,
                                     env.coefficient);
    game::RwTextureDestroy(texture);

    const ReflectionStream data = {{env.scale[0], env.scale[1]},
                                   {env.transScale[0], env.transScale[1]},
                                   env.shininess,
                                   0};
    game::ReadReflectionPlugin(material, &data, sizeof(data));
}

void AttachSpecular(game::RpMaterial* material, const SpecularExtras& specular) {
    SpecularStream data = {};
    data.specularity = specular.factor;
    const std::string name = TextureRefName(specular.texture);
    std::strncpy(data.textureName, name.c_str(), sizeof(data.textureName) - 1);
    game::ReadSpecularPlugin(material, &data, sizeof(data));
}

}  // namespace

uint32_t SamplerFilterAddressing(const cgltf_sampler* sampler) {
    if (!sampler) {
        return game::kFilterLinearMipLinear | (game::kAddressWrap << 8) |
               (game::kAddressWrap << 12);
    }
    return Filter(sampler->min_filter, sampler->mag_filter) | (Address(sampler->wrap_s) << 8) |
           (Address(sampler->wrap_t) << 12);
}

MaterialSpec DescribeMaterial(const GltfDocument& document, const cgltf_material* material) {
    MaterialSpec spec;
    if (!material) {
        return spec;
    }

    const MaterialExtras& extras = document.Material(material);
    if (material->has_pbr_metallic_roughness) {
        const cgltf_pbr_metallic_roughness& pbr = material->pbr_metallic_roughness;
        spec.color = {ToByte(pbr.base_color_factor[0]), ToByte(pbr.base_color_factor[1]),
                      ToByte(pbr.base_color_factor[2]), ToByte(pbr.base_color_factor[3])};
        const cgltf_texture* texture = pbr.base_color_texture.texture;
        if (texture && texture->image) {
            spec.texture = ImageTextureName(texture->image);
            spec.filterAddressing = SamplerFilterAddressing(texture->sampler);
        }
    }
    spec.surface = {extras.ambient, extras.specular, extras.diffuse};
    spec.envMap = extras.envMap;
    spec.specular = extras.specularMap;
    if (extras.uvAnimations) {
        core::Log("material %s: uvAnimations are not loaded yet",
                  material->name ? material->name : "");
    }
    return spec;
}

game::RpMaterial* CreateMaterial(const MaterialSpec& spec) {
    game::RpMaterial* material = game::RpMaterialCreate();
    if (!material) {
        return nullptr;
    }
    material->color = spec.color;
    material->surfaceProps = spec.surface;

    if (!spec.texture.empty()) {
        game::RwTexture* texture = game::RwTextureRead(spec.texture.c_str(), nullptr);
        if (texture) {
            if (spec.filterAddressing != 0) {
                texture->filterAddressing = spec.filterAddressing;
            }
            game::RpMaterialSetTexture(material, texture);
            game::RwTextureDestroy(texture);
        } else {
            core::Log("texture %s not found", spec.texture.c_str());
        }
    }
    if (spec.envMap.present) {
        AttachEnvMap(material, spec.envMap);
    }
    if (spec.specular.present) {
        AttachSpecular(material, spec.specular);
    }
    return material;
}

}  // namespace model
