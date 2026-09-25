#pragma once

#include "game/rw_types.h"
#include "model/extras.h"
#include "model/gltf_document.h"

#include <cstdint>
#include <string>

namespace model {

// Everything an RpMaterial gets, before RenderWare objects exist.
struct MaterialSpec {
    game::RwRGBA color = {255, 255, 255, 255};
    // Texture name looked up with RwTextureRead; empty for none.
    std::string texture;
    // Sampler state for the texture; 0 keeps the texture's own.
    uint32_t filterAddressing = 0;
    game::RwSurfaceProperties surface = {1.0f, 1.0f, 1.0f};
    EnvMapExtras envMap;
    SpecularExtras specular;
};

// Maps a glTF material and its extras to a spec (format.md section 3.6).
// A null material gives the default white material.
MaterialSpec DescribeMaterial(const GltfDocument& document, const cgltf_material* material);

// The sampler of a texture as RW filterAddressing (filter | u << 8 | v << 12).
uint32_t SamplerFilterAddressing(const cgltf_sampler* sampler);

// Creates the RpMaterial. Texture lookups go through RwTextureRead, so the
// caller decides which dictionaries are searched.
game::RpMaterial* CreateMaterial(const MaterialSpec& spec);

}  // namespace model
