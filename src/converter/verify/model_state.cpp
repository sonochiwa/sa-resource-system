#include "converter/verify/model_state.h"

#include "converter/ascii_text.h"

#include <cstdio>

namespace verify {

namespace {

// Floats in keys keep six significant digits: enough to tell vanilla values
// apart, coarse enough to ignore the last bit a text round trip may change.
std::string Number(float value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.6g", static_cast<double>(value));
    return text;
}

}

std::string MaterialKey(const MaterialState& material) {
    std::string key;
    for (uint8_t channel : material.colour) {
        key += std::to_string(channel) + ",";
    }
    key += "|" + ToLowerAscii(material.texture) + "|" + Number(material.ambient) + "," +
           Number(material.diffuse) + "," + Number(material.specular);
    if (material.envMap) {
        key += "|env " + ToLowerAscii(material.envTexture) + " " +
               Number(material.envCoefficient) + (material.envFramebufferAlpha ? " fb" : "");
    }
    if (material.reflection) {
        key += "|refl";
        for (float value : material.reflectionValues) {
            key += " " + Number(value);
        }
    }
    if (material.specularMaterial) {
        key += "|spec " + Number(material.specularLevel) + " " +
               ToLowerAscii(material.specularTexture);
    }
    return key;
}

bool NeedsModulate(const std::vector<MaterialState>& materials) {
    for (const MaterialState& material : materials) {
        for (uint8_t channel : material.colour) {
            if (channel != 255) {
                return true;
            }
        }
    }
    return false;
}

bool SameName(const std::string& a, const std::string& b) {
    return ToLowerAscii(a) == ToLowerAscii(b);
}

}
