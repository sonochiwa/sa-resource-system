#pragma once

#include "model/gltf_document.h"

#include <string>

namespace model {

// A texture of one PBR slot: the name it registers under in the model's
// dictionary and the UV set it reads; an empty name means none.
struct PbrTexture {
    std::string name;
    int texCoord = 0;
};

// The metallic-roughness data of a glTF material that the PBR render path
// draws (format.md 3.6). Factors are glTF values, emissive already scaled by
// KHR_materials_emissive_strength.
struct PbrSpec {
    bool present = false;
    int baseColorTexCoord = 0;
    float metallic = 1.0f;
    float roughness = 1.0f;
    PbrTexture metallicRoughness;
    PbrTexture normal;
    float normalScale = 1.0f;
    PbrTexture occlusion;
    float occlusionStrength = 1.0f;
    PbrTexture emissive;
    float emissiveFactor[3] = {0.0f, 0.0f, 0.0f};
};

// A material carries PBR data when it has a metallic-roughness, normal,
// occlusion or emissive texture, a non-zero emissive factor, or factors
// other than the converter's metallic 0 and roughness 1. Lamp lenses never
// do: the engine swaps their texture, and their emissive texture is only an
// editor preview (format.md 5.5).
PbrSpec DescribePbr(const GltfDocument& document, const cgltf_material* material);

}  // namespace model
