#include "model/pbr_spec.h"

namespace model {
namespace {

// The metallic and roughness factors the converter writes for vanilla
// materials, which keep the stock look.
constexpr float kStockMetallic = 0.0f;
constexpr float kStockRoughness = 1.0f;

PbrTexture TextureOf(const cgltf_texture_view& view) {
    PbrTexture texture;
    if (view.texture && view.texture->image) {
        texture.name = ImageTextureName(view.texture->image);
        texture.texCoord = view.texcoord;
    }
    return texture;
}

}  // namespace

PbrSpec DescribePbr(const GltfDocument& document, const cgltf_material* material) {
    PbrSpec spec;
    if (!material || !document.Material(material).light.empty()) {
        return spec;
    }
    const cgltf_pbr_metallic_roughness& pbr = material->pbr_metallic_roughness;
    spec.baseColorTexCoord = pbr.base_color_texture.texcoord;
    spec.metallic = pbr.metallic_factor;
    spec.roughness = pbr.roughness_factor;
    spec.metallicRoughness = TextureOf(pbr.metallic_roughness_texture);
    spec.normal = TextureOf(material->normal_texture);
    spec.normalScale = material->normal_texture.scale;
    spec.occlusion = TextureOf(material->occlusion_texture);
    spec.occlusionStrength = material->occlusion_texture.scale;
    spec.emissive = TextureOf(material->emissive_texture);
    const float strength =
        material->has_emissive_strength ? material->emissive_strength.emissive_strength : 1.0f;
    bool emits = false;
    for (int i = 0; i < 3; ++i) {
        spec.emissiveFactor[i] = material->emissive_factor[i] * strength;
        emits = emits || spec.emissiveFactor[i] > 0.0f;
    }
    spec.present = !spec.metallicRoughness.name.empty() || !spec.normal.name.empty() ||
                   !spec.occlusion.name.empty() || emits || spec.metallic != kStockMetallic ||
                   spec.roughness != kStockRoughness;
    return spec;
}

}  // namespace model
