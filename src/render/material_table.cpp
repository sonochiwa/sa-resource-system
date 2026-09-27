#include "render/material_table.h"

#include "core/hook.h"
#include "core/log.h"
#include "game/render_addresses.h"
#include "game/rw_api.h"

#include <mutex>
#include <unordered_map>

namespace render {
namespace {

using DestroyFunction = int32_t(__cdecl*)(game::RpMaterial*);

DestroyFunction g_destroy = nullptr;
// Set once the destroy hook exists; without it entries would outlive their
// materials, so nothing is recorded.
bool g_active = false;
std::mutex g_mutex;
std::unordered_map<const game::RpMaterial*, PbrMaterial> g_materials;

game::RwTexture* ReadTexture(const model::PbrTexture& texture, const char* slot) {
    if (texture.name.empty()) {
        return nullptr;
    }
    game::RwTexture* found = game::RwTextureRead(texture.name.c_str(), nullptr);
    if (!found) {
        core::Log("%s texture %s not found", slot, texture.name.c_str());
    }
    return found;
}

void ReleaseTextures(const PbrMaterial& material) {
    for (game::RwTexture* texture : {material.metallicRoughness, material.normal,
                                     material.occlusion, material.emissiveTexture}) {
        if (texture) {
            game::RwTextureDestroy(texture);
        }
    }
}

// RpMaterialDestroy frees the material when its last reference goes.
int32_t __cdecl DestroyHook(game::RpMaterial* material) {
    if (material && material->refCount == 1) {
        std::lock_guard<std::mutex> lock(g_mutex);
        const auto found = g_materials.find(material);
        if (found != g_materials.end()) {
            ReleaseTextures(found->second);
            g_materials.erase(found);
        }
    }
    return g_destroy(material);
}

}  // namespace

void AttachMaterial(game::RpMaterial* material, const model::PbrSpec& spec) {
    if (!g_active || !material) {
        return;
    }
    PbrMaterial data;
    data.metallic = spec.metallic;
    data.roughness = spec.roughness;
    data.normalScale = spec.normalScale;
    data.occlusionStrength = spec.occlusionStrength;
    for (int i = 0; i < 3; ++i) {
        data.emissive[i] = spec.emissiveFactor[i];
    }
    data.metallicRoughness = ReadTexture(spec.metallicRoughness, "metallic-roughness");
    data.normal = ReadTexture(spec.normal, "normal");
    data.occlusion = ReadTexture(spec.occlusion, "occlusion");
    data.emissiveTexture = ReadTexture(spec.emissive, "emissive");
    data.baseColorTexCoord = spec.baseColorTexCoord;
    data.metallicRoughnessTexCoord = spec.metallicRoughness.texCoord;
    data.normalTexCoord = spec.normal.texCoord;
    data.occlusionTexCoord = spec.occlusion.texCoord;
    data.emissiveTexCoord = spec.emissive.texCoord;
    core::Log("PBR material: metallic %.2f roughness %.2f, textures%s%s%s%s", data.metallic,
              data.roughness, data.metallicRoughness ? " metallic-roughness" : "",
              data.normal ? " normal" : "", data.occlusion ? " occlusion" : "",
              data.emissiveTexture ? " emissive" : "");
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto inserted = g_materials.emplace(material, data);
    if (!inserted.second) {
        ReleaseTextures(inserted.first->second);
        inserted.first->second = data;
    }
}

const PbrMaterial* FindMaterial(const game::RpMaterial* material) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto found = g_materials.find(material);
    return found != g_materials.end() ? &found->second : nullptr;
}

bool GeometryHasPbr(const game::RpGeometry* geometry) {
    if (!geometry) {
        return false;
    }
    const game::RpMaterialList& list = geometry->matList;
    for (int32_t i = 0; i < list.numMaterials; ++i) {
        if (FindMaterial(list.materials[i])) {
            return true;
        }
    }
    return false;
}

bool CreateMaterialHooks() {
    g_active = core::CreateHook(game::kMaterialDestroyHook, reinterpret_cast<void*>(&DestroyHook),
                                reinterpret_cast<void**>(&g_destroy));
    return g_active;
}

}  // namespace render
