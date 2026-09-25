#pragma once

#include "converter/formats/byte_reader.h"

#include <array>
#include <cstdint>
#include <string>

// Material Effects (MatFX) material plugin: an effect type for the material
// and two effect slots with their parameters and textures. librw reads this
// chunk too; the tool parses it to measure which effects the game uses.
namespace formats {

// Material effect types: 0 none, 1 bump map, 2 environment map, 3 bump and
// environment map, 4 dual texture, 5 UV transform, 6 dual texture and UV
// transform. Slot types use 0, 1, 2, 4 and 5.
struct MaterialEffectSlot {
    uint32_t type = 0;
    // Bump map and environment map strength.
    float coefficient = 0.0f;
    // Environment map: whether the frame buffer alpha is used.
    uint32_t frameBufferAlpha = 0;
    // Dual texture: RenderWare source and destination blend modes.
    uint32_t sourceBlend = 0;
    uint32_t destinationBlend = 0;
    // Bump map: the bumped texture and the bump texture. Environment map and
    // dual texture use the first entry only.
    std::array<std::string, 2> textures;
    std::array<bool, 2> hasTexture{};
};

struct MaterialEffects {
    uint32_t type = 0;
    std::array<MaterialEffectSlot, 2> slots;
};

ParseStatus ParseMaterialEffects(ByteSpan data, MaterialEffects& effects);

// The atomic MatFX chunk: whether effects are enabled for the atomic.
ParseStatus ParseAtomicMaterialEffects(ByteSpan data, bool& enabled);

const char* MaterialEffectName(uint32_t type);

}
