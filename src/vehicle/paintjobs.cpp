#include "vehicle/paintjobs.h"

#include "core/log.h"
#include "game/addresses.h"
#include "game/game_api.h"

namespace vehicle {
namespace {

const cgltf_image* VariantImage(const model::GltfDocument& document, cgltf_size variant) {
    const cgltf_data& data = document.data();
    for (cgltf_size m = 0; m < data.meshes_count; ++m) {
        const cgltf_mesh& mesh = data.meshes[m];
        for (cgltf_size p = 0; p < mesh.primitives_count; ++p) {
            const cgltf_primitive& primitive = mesh.primitives[p];
            for (cgltf_size k = 0; k < primitive.mappings_count; ++k) {
                const cgltf_material_mapping& mapping = primitive.mappings[k];
                const cgltf_texture* texture =
                    mapping.material->pbr_metallic_roughness.base_color_texture.texture;
                if (mapping.variant == variant && texture && texture->image &&
                    document.Material(mapping.material).remap) {
                    return texture->image;
                }
            }
        }
    }
    return nullptr;
}

}  // namespace

std::vector<const cgltf_image*> PaintjobImages(const model::GltfDocument& document) {
    std::vector<const cgltf_image*> images;
    const cgltf_size count = document.data().variants_count;
    if (count > game::kVehicleRemapCount) {
        core::Log("%u paintjob variants; the engine keeps four",
                  static_cast<unsigned>(count));
    }
    for (cgltf_size i = 0; i < count && i < game::kVehicleRemapCount; ++i) {
        images.push_back(VariantImage(document, i));
    }
    return images;
}

void AssignPaintjobSlots(void* modelInfo, size_t variants, const char* modelName) {
    size_t slots = 0;
    for (size_t i = 0; i < game::kVehicleRemapCount; ++i) {
        if (game::RemapTxdSlot(modelInfo, i) < 0) {
            continue;
        }
        if (slots >= variants) {
            game::SetRemapTxdSlot(modelInfo, i, -1);
        }
        ++slots;
    }
    if (variants > slots) {
        core::Log("%s: %u paintjob variants, %u paintjob TXD slots; the rest are not loaded",
                  modelName, static_cast<unsigned>(variants), static_cast<unsigned>(slots));
    }
}

}  // namespace vehicle
