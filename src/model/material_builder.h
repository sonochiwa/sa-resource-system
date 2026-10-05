#pragma once

#include "game/rw_types.h"
#include "model/extras.h"
#include "model/gltf_document.h"
#include "model/pbr_spec.h"

#include <string>

namespace model {

// Everything an RpMaterial gets, before RenderWare objects exist.
struct MaterialSpec {
    game::RwRGBA color = {255, 255, 255, 255};
    // Texture name looked up with RwTextureRead; empty for none.
    std::string texture;
    game::RwSurfaceProperties surface = {1.0f, 1.0f, 1.0f};
    EnvMapExtras envMap;
    ReflectionExtras reflection;
    // RW name of the environment texture; empty: the engine's default.
    std::string envTexture;
    SpecularExtras specular;
    // MatFX dual texture and bump map, texture references as RW names.
    DualTextureExtras dualTexture;
    BumpMapExtras bumpMap;
    // The material plays UV animations, which the dual texture effect
    // applies too (rpMATFXEFFECTDUALUVTRANSFORM).
    bool uvAnimations = false;
    // Drawn by the PBR path when present (render/material_table.h).
    PbrSpec pbr;
};

// Maps a glTF material and its extras to a spec (format.md 5.6, 5.7). A null
// material gives the default white material. The texture's filter and
// addressing belong to the dictionary that owns it.
MaterialSpec DescribeMaterial(const GltfDocument& document, const cgltf_material* material);

// The material has a MatFX effect (environment map, dual texture or bump
// map), so its atomic needs MatFX enabled.
bool NeedsMatFx(const MaterialSpec& spec);

// Creates the RpMaterial. Texture lookups go through RwTextureRead, so the
// caller decides which dictionaries are searched.
game::RpMaterial* CreateMaterial(const MaterialSpec& spec);

}  // namespace model
