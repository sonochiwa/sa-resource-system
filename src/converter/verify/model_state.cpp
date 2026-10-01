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

void AddAtomic(FrameState& frame, int geometry) {
    if (frame.geometry < 0) {
        frame.geometry = geometry;
    } else {
        frame.moreGeometries.push_back(geometry);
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
    if (!material.matFx.empty()) {
        key += "|" + material.matFx;
    }
    if (material.legacyColour[0] >= 0) {
        key += "|legacy " + std::to_string(material.legacyColour[0]) + "," +
               std::to_string(material.legacyColour[1]) + "," +
               std::to_string(material.legacyColour[2]);
    }
    return key;
}

std::string MatFxKey(bool dual, const std::string& dualTexture, uint32_t sourceBlend,
                     uint32_t destinationBlend, bool bump, float coefficient,
                     const std::string& bumpTexture, const std::string& bumpedTexture) {
    std::string key;
    if (dual) {
        key += "dual " + ToLowerAscii(dualTexture) + " " + std::to_string(sourceBlend) + " " +
               std::to_string(destinationBlend);
    }
    if (bump) {
        key += (key.empty() ? "" : " ") + std::string("bump ") + Number(coefficient) + " " +
               ToLowerAscii(bumpTexture) + " " + ToLowerAscii(bumpedTexture);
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
