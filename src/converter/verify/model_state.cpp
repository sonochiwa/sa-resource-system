#include "converter/verify/model_state.h"

#include "converter/ascii_text.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <utility>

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
    key += "|" + ToLowerAscii(material.texture) + " f" + std::to_string(material.textureFilter) +
           "|" + Number(material.ambient) + "," +
           Number(material.diffuse) + "," + Number(material.specular);
    if (material.envMap) {
        key += "|env " + ToLowerAscii(material.envTexture) + " " +
               Number(material.envCoefficient) + (material.envFramebufferAlpha ? " fb" : "");
        if (material.reflection) {
            for (float value : material.reflectionValues) {
                key += " " + Number(value);
            }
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

uint32_t LoaderFilterFromRw(uint32_t filterAddressing) {
    constexpr uint32_t kMipNearest = 3;
    constexpr uint32_t kLinearMipLinear = 6;
    constexpr uint32_t kWrap = 1;
    constexpr uint32_t kClamp = 3;
    constexpr uint32_t kBorder = 4;
    const uint32_t filter = filterAddressing & 0xFF;
    const bool point = filter == 1 || filter == 3 || filter == 4;
    uint32_t result = point ? kMipNearest : kLinearMipLinear;
    for (const int shift : {8, 12}) {
        uint32_t address = (filterAddressing >> shift) & 0xF;
        address = address == 0 ? kWrap : (address == kBorder ? kClamp : address);
        result |= address << shift;
    }
    return result;
}

bool SameName(const std::string& a, const std::string& b) {
    return ToLowerAscii(a) == ToLowerAscii(b);
}

void SetSkin(VertexState& vertex, const std::array<uint8_t, 4>& bones,
             const std::array<float, 4>& weights) {
    std::array<std::pair<float, uint8_t>, 4> influences{};
    size_t used = 0;
    for (size_t i = 0; i < 4; ++i) {
        if (weights[i] == 0.0f) {
            continue;
        }
        size_t slot = 0;
        while (slot < used && influences[slot].second != bones[i]) {
            ++slot;
        }
        influences[slot] = {influences[slot].first + weights[i], bones[i]};
        used = slot == used ? used + 1 : used;
    }
    std::sort(influences.begin(), influences.begin() + static_cast<std::ptrdiff_t>(used),
              [](const auto& a, const auto& b) {
                  return a.first != b.first ? a.first > b.first : a.second < b.second;
              });
    for (size_t i = 0; i < 4; ++i) {
        vertex.weights[i] = influences[i].first;
        vertex.bones[i] = influences[i].second;
    }
}

}
