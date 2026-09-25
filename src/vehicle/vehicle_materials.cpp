#include "vehicle/vehicle_materials.h"

#include "core/log.h"

#include <cstdint>
#include <iterator>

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

constexpr const char* kLightsTexture = "vehiclelights128";
constexpr const char* kPlateTexture = "carplate";
constexpr const char* kPlateBackTexture = "carpback";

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
            spec.filterAddressing = 0;
        } else {
            core::Log("unknown light %s", extras.light.c_str());
        }
    }
    if (extras.plate) {
        spec.texture = kPlateTexture;
    } else if (extras.plateBack) {
        spec.texture = kPlateBackTexture;
    }
    if (extras.remap) {
        core::Log("paintjob remaps are not loaded yet");
    }
}

}  // namespace vehicle
