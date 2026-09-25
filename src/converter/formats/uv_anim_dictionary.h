#pragma once

#include "converter/formats/byte_reader.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// UV Animation Dictionary chunk that precedes the clump in DFFs with
// animated textures. Materials name the animations they play.
namespace formats {

struct UvAnimKeyFrame {
    float time = 0.0f;
    // RenderWare UV animation parameters: rotation, scale U and V, skew,
    // offset U and V for the parameter interpolator; the linear interpolator
    // reads the same six floats as a 2x3 matrix.
    std::array<float, 6> uv{};
    // Index of an earlier key frame; meaningless on the opening key frames at
    // time 0.
    int32_t previous = -1;
};

struct UvAnimation {
    uint32_t version = 0;
    // 0x1C0 linear, 0x1C1 parameter interpolation.
    uint32_t typeId = 0;
    uint32_t flags = 0;
    float duration = 0.0f;
    uint32_t unused = 0;
    std::string name;
    std::array<float, 8> nodeToUvChannel{};
    std::vector<UvAnimKeyFrame> frames;
};

// data is the payload of the UV Animation Dictionary chunk.
ParseStatus ParseUvAnimDictionary(ByteSpan data, std::vector<UvAnimation>& animations);

}
