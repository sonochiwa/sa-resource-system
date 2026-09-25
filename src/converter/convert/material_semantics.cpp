#include "converter/convert/material_semantics.h"

#include "converter/ascii_text.h"

namespace convert {

namespace {

struct MagicColour {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    const char* value;
};

constexpr MagicColour kPaintColours[] = {
    {60, 255, 0, "primary"},
    {255, 0, 175, "secondary"},
    {0, 255, 255, "tertiary"},
    {255, 0, 255, "quaternary"},
};

constexpr MagicColour kLightColours[] = {
    {255, 175, 0, "headlightLeft"},
    {0, 255, 200, "headlightRight"},
    {185, 255, 0, "tailLightLeft"},
    {255, 60, 0, "tailLightRight"},
};

template <size_t Count>
const char* Match(const MagicColour (&table)[Count], uint8_t r, uint8_t g, uint8_t b) {
    for (const MagicColour& colour : table) {
        if (colour.r == r && colour.g == g && colour.b == b) {
            return colour.value;
        }
    }
    return nullptr;
}

template <size_t Count>
bool Lookup(const MagicColour (&table)[Count], const std::string& value, uint8_t rgb[3]) {
    for (const MagicColour& colour : table) {
        if (value == colour.value) {
            rgb[0] = colour.r;
            rgb[1] = colour.g;
            rgb[2] = colour.b;
            return true;
        }
    }
    return false;
}

}

const char* PaintSlotForColour(uint8_t r, uint8_t g, uint8_t b) {
    return Match(kPaintColours, r, g, b);
}

const char* LightForColour(uint8_t r, uint8_t g, uint8_t b) {
    return Match(kLightColours, r, g, b);
}

bool ColourForPaintSlot(const std::string& slot, uint8_t rgb[3]) {
    return Lookup(kPaintColours, slot, rgb);
}

bool ColourForLight(const std::string& light, uint8_t rgb[3]) {
    return Lookup(kLightColours, light, rgb);
}

const char* EnvMapModeForTexture(const std::string& texture) {
    // CCustomCarEnvMapPipeline: a name starting with 'x' selects the shine wave.
    return !texture.empty() && texture[0] == 'x' ? "wave" : "camera";
}

bool SameTextureName(const std::string& a, const char* b) {
    return ToLowerAscii(a) == b;
}

bool IsRemapTexture(const std::string& texture) {
    return texture.compare(0, std::string(kRemapPrefix).size(), kRemapPrefix) == 0;
}

}
