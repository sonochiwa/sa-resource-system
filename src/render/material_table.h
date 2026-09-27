#pragma once

#include "game/rw_types.h"
#include "model/pbr_spec.h"

// PBR data of RenderWare materials, in a table keyed by the RpMaterial
// pointer. A material plugin would carry it inside the material, but plugins
// must be registered while RenderWare starts up (PluginAttach in game state
// 0), which the plugin's init thread races; the table needs no registration,
// and a hook on RpMaterialDestroy drops an entry with its material.
namespace render {

struct PbrMaterial {
    float metallic = 1.0f;
    float roughness = 1.0f;
    float normalScale = 1.0f;
    float occlusionStrength = 1.0f;
    float emissive[3] = {0.0f, 0.0f, 0.0f};
    // Each texture holds one reference of its own; nullptr when unused.
    game::RwTexture* metallicRoughness = nullptr;
    game::RwTexture* normal = nullptr;
    game::RwTexture* occlusion = nullptr;
    game::RwTexture* emissiveTexture = nullptr;
    // UV set (0 or 1) of the base colour and of each texture above.
    int baseColorTexCoord = 0;
    int metallicRoughnessTexCoord = 0;
    int normalTexCoord = 0;
    int occlusionTexCoord = 0;
    int emissiveTexCoord = 0;
};

// Records the material's PBR data. Textures are looked up with
// RwTextureRead, so the caller decides which dictionaries are searched, as
// for the base colour texture.
void AttachMaterial(game::RpMaterial* material, const model::PbrSpec& spec);

// The material's PBR data, or nullptr for a stock material.
const PbrMaterial* FindMaterial(const game::RpMaterial* material);

// True when any material of the geometry has PBR data.
bool GeometryHasPbr(const game::RpGeometry* geometry);

// Queues the RpMaterialDestroy hook; live after core::ApplyQueuedHooks().
bool CreateMaterialHooks();

}  // namespace render
