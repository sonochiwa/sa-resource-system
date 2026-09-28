#include "model/material_builder.h"

#include "core/log.h"
#include "game/game_api.h"
#include "game/rw_api.h"
#include "model/colour_space.h"
#include "render/material_table.h"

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

void AttachReflection(game::RpMaterial* material, const float (&scale)[2],
                      const float (&transScale)[2], float shininess) {
    const ReflectionStream data = {
        {scale[0], scale[1]}, {transScale[0], transScale[1]}, shininess, 0};
    game::ReadReflectionPlugin(material, &data, sizeof(data));
}

void AttachEnvMap(game::RpMaterial* material, const MaterialSpec& spec) {
    game::RwTexture* texture = nullptr;
    if (!spec.envTexture.empty()) {
        texture = game::RwTextureRead(spec.envTexture.c_str(), nullptr);
        if (!texture) {
            core::Log("env map texture %s not found", spec.envTexture.c_str());
        }
    }
    const EnvMapExtras& env = spec.envMap;
    game::RpMatFXMaterialSetEffects(material, game::kMatFxEnvMap);
    if (texture) {
        game::RpMatFXMaterialSetupEnvMap(material, texture, nullptr, env.frameBufferAlpha ? 1 : 0,
                                         env.coefficient);
        game::RwTextureDestroy(texture);
    } else {
        // SetupEnvMap takes a reference on the texture and cannot take none;
        // a DFF env map without texture only sets these two.
        game::RpMatFXMaterialSetEnvMapFrameBufferAlpha(material, env.frameBufferAlpha ? 1 : 0);
        game::RpMatFXMaterialSetEnvMapCoefficient(material, env.coefficient);
    }
    if (env.reflectionValues || !spec.engineReflectionDefaults) {
        AttachReflection(material, env.scale, env.transScale, env.shininess);
    }
}

void AttachSpecular(game::RpMaterial* material, const SpecularExtras& specular) {
    SpecularStream data = {};
    data.specularity = specular.factor;
    const std::string name = TextureRefName(specular.texture);
    std::strncpy(data.textureName, name.c_str(), sizeof(data.textureName) - 1);
    game::ReadSpecularPlugin(material, &data, sizeof(data));
}

}  // namespace

MaterialSpec DescribeMaterial(const GltfDocument& document, const cgltf_material* material) {
    MaterialSpec spec;
    if (!material) {
        return spec;
    }

    const MaterialExtras& extras = document.Material(material);
    if (material->has_pbr_metallic_roughness) {
        const cgltf_pbr_metallic_roughness& pbr = material->pbr_metallic_roughness;
        const float* factor = pbr.base_color_factor;
        spec.color = {ToSrgb8(factor[0]), ToSrgb8(factor[1]), ToSrgb8(factor[2]),
                      ToByte(factor[3])};
        const cgltf_texture* texture = pbr.base_color_texture.texture;
        if (texture && texture->image) {
            spec.texture = ImageTextureName(texture->image);
        }
    }
    spec.surface = {extras.ambient, extras.specular, extras.diffuse};
    spec.envMap = extras.envMap;
    spec.reflection = extras.reflection;
    spec.envTexture = TextureRefName(extras.envMap.texture);
    spec.specular = extras.specularMap;
    spec.pbr = DescribePbr(document, material);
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
            game::RpMaterialSetTexture(material, texture);
            game::RwTextureDestroy(texture);
        } else {
            core::Log("texture %s not found", spec.texture.c_str());
        }
    }
    if (spec.envMap.present) {
        AttachEnvMap(material, spec);
    } else if (spec.reflection.present) {
        const ReflectionExtras& reflection = spec.reflection;
        AttachReflection(material, reflection.scale, reflection.transScale, reflection.shininess);
    }
    if (spec.specular.present) {
        AttachSpecular(material, spec.specular);
    }
    if (spec.pbr.present) {
        render::AttachMaterial(material, spec.pbr);
    }
    return material;
}

}  // namespace model
