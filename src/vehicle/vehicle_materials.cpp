#include "vehicle/vehicle_materials.h"

#include "core/log.h"
#include "game/texture_types.h"

#include <cstdint>
#include <iterator>
#include <set>

namespace vehicle {
namespace {

struct MagicColour {
    const char* key;
    uint8_t red, green, blue;
};

// CVehicleModelInfo::SetEditableMaterialsCB compares material RGB with these
// exactly, alpha ignored.
constexpr MagicColour kPaintColours[] = {
    {"primary", 60, 255, 0},
    {"secondary", 255, 0, 175},
    {"tertiary", 0, 255, 255},
    {"quaternary", 255, 0, 255},
};

// Lens colours; they only count on a material whose texture is the very
// vehiclelights128 texture object of vehicle.txd.
constexpr MagicColour kLightColours[] = {
    {"headlightLeft", 255, 175, 0},
    {"headlightRight", 0, 255, 200},
    {"tailLightLeft", 185, 255, 0},
    {"tailLightRight", 255, 60, 0},
};

constexpr char kLightsTexture[] = "vehiclelights128";
constexpr char kPlateTexture[] = "carplate";
constexpr char kPlateBackTexture[] = "carpback";
constexpr char kDirtTexture[] = "vehiclegrunge256";
// CVehicleModelInfo::FindTextureCB (0x4C7510) marks a texture whose name
// starts with remap as the paintjob slot (strncmp at 0x4C7542).
constexpr char kRemapPrefix[] = "remap";
// CCustomCarEnvMapPipeline picks the scrolling shine for env textures whose
// name starts with x, the camera shine for the others.
constexpr char kWavePrefix = 'x';
constexpr char kWaveWhite[] = "xwhite";

bool ApplyMagic(const MagicColour* table, size_t count, const std::string& key,
                game::RwRGBA& color) {
    for (size_t i = 0; i < count; ++i) {
        if (key == table[i].key) {
            color.red = table[i].red;
            color.green = table[i].green;
            color.blue = table[i].blue;
            return true;
        }
    }
    return false;
}

// A derived name is cut to the length of a texture name, the same for the
// material and the copy it names.
std::string RemapName(const std::string& texture) {
    return texture.compare(0, sizeof(kRemapPrefix) - 1, kRemapPrefix) == 0
               ? texture
               : (kRemapPrefix + texture).substr(0, game::kMaxTextureName);
}

// The name an env texture needs for its mode; empty for the engine default.
std::string EnvName(const model::EnvMapExtras& env, const std::string& texture) {
    const bool wave = env.mode == "wave";
    if (texture.empty()) {
        return wave ? kWaveWhite : "";
    }
    if (wave && texture[0] != kWavePrefix) {
        return (kWavePrefix + texture).substr(0, game::kMaxTextureName);
    }
    if (!wave && texture[0] == kWavePrefix) {
        return "_" + texture.substr(1);
    }
    return texture;
}

const cgltf_image* ImageNamed(const model::GltfDocument& document, const std::string& name) {
    const cgltf_data& data = document.data();
    for (cgltf_size i = 0; i < data.images_count; ++i) {
        if (!document.IsDds(&data.images[i]) &&
            _stricmp(model::ImageTextureName(&data.images[i]).c_str(), name.c_str()) == 0) {
            return &data.images[i];
        }
    }
    return nullptr;
}

}  // namespace

void ApplyVehicleConventions(const model::MaterialExtras& extras, model::MaterialSpec& spec) {
    if (!extras.paint.empty() &&
        !ApplyMagic(kPaintColours, std::size(kPaintColours), extras.paint, spec.color)) {
        core::Log("unknown paint slot %s", extras.paint.c_str());
    }
    if (!extras.light.empty()) {
        if (ApplyMagic(kLightColours, std::size(kLightColours), extras.light, spec.color)) {
            // FindTextureCB resolves the name from vehicle.txd first, which
            // yields the pointer the lamp code compares against.
            spec.texture = kLightsTexture;
        } else {
            core::Log("unknown light %s", extras.light.c_str());
        }
    }
    if (extras.plate) {
        spec.texture = kPlateTexture;
    } else if (extras.plateBack) {
        spec.texture = kPlateBackTexture;
    } else if (extras.dirt) {
        spec.texture = kDirtTexture;
    } else if (extras.remap && !spec.texture.empty()) {
        spec.texture = RemapName(spec.texture);
    }
    if (extras.envMap.present) {
        spec.envTexture = EnvName(extras.envMap, spec.envTexture);
    }
}

std::vector<texture::TextureCopy> ConventionCopies(
    const model::GltfDocument& document,
    const std::function<bool(const std::string&)>& providedElsewhere) {
    const cgltf_data& data = document.data();
    std::vector<texture::TextureCopy> copies;
    std::set<std::string> names;
    // Paintjob variant materials bind their textures from the paintjob TXDs.
    std::set<const cgltf_material*> used;
    for (cgltf_size m = 0; m < data.meshes_count; ++m) {
        for (cgltf_size p = 0; p < data.meshes[m].primitives_count; ++p) {
            used.insert(data.meshes[m].primitives[p].material);
        }
    }
    const auto add = [&](const cgltf_image* image, const std::string& uri,
                         const std::string& original, const std::string& name) {
        if (name.empty() || _stricmp(name.c_str(), original.c_str()) == 0 ||
            providedElsewhere(name) || !names.insert(name).second) {
            return;
        }
        copies.push_back({image, image ? std::string() : uri, name});
    };
    for (cgltf_size i = 0; i < data.materials_count; ++i) {
        if (used.count(&data.materials[i]) == 0) {
            continue;
        }
        const model::MaterialExtras& extras = document.Material(&data.materials[i]);
        const cgltf_texture* texture =
            data.materials[i].pbr_metallic_roughness.base_color_texture.texture;
        if (extras.remap && texture && texture->image && !extras.plate && !extras.plateBack &&
            !extras.dirt) {
            const std::string name = model::ImageTextureName(texture->image);
            add(texture->image, "", name, RemapName(name));
        }
        if (extras.envMap.present) {
            const std::string name = model::TextureRefName(extras.envMap.texture);
            add(ImageNamed(document, name), extras.envMap.texture, name,
                EnvName(extras.envMap, name));
        }
    }
    return copies;
}

}  // namespace vehicle
