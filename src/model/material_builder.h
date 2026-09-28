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
    // An env map without reflection values leaves the Reflection Material
    // plugin at the engine's defaults instead of the format's (clumps loaded
    // by name, whose DFF materials may lack the plugin).
    bool engineReflectionDefaults = false;
    // Drawn by the PBR path when present (render/material_table.h).
    PbrSpec pbr;
};

// Maps a glTF material and its extras to a spec (format.md 3.6, 3.7). A null
// material gives the default white material. The texture's filter and
// addressing belong to the dictionary that owns it.
MaterialSpec DescribeMaterial(const GltfDocument& document, const cgltf_material* material);

// Creates the RpMaterial. Texture lookups go through RwTextureRead, so the
// caller decides which dictionaries are searched.
game::RpMaterial* CreateMaterial(const MaterialSpec& spec);

}  // namespace model
