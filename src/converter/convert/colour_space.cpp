#include "converter/convert/colour_space.h"

#include "model/colour_space.h"

#include <cmath>

namespace convert {

namespace {

constexpr double kByteMax = 255.0;
constexpr double kU16Max = 65535.0;

}

double ToLinear(uint8_t srgb) {
    return model::SrgbToLinear(srgb / kByteMax);
}

uint8_t ToSrgb8(double linear) {
    return model::ToSrgb8(linear);
}

uint16_t ToLinearU16(uint8_t srgb) {
    return static_cast<uint16_t>(std::lround(ToLinear(srgb) * kU16Max));
}

bool CheckColourRoundTrip(std::string& error) {
    for (int b = 0; b < 256; ++b) {
        const uint8_t byte = static_cast<uint8_t>(b);
        const float stored = static_cast<float>(ToLinear(byte));
        if (ToSrgb8(stored) != byte) {
            error = "sRGB byte " + std::to_string(b) + " does not survive float32 storage";
            return false;
        }
        if (ToSrgb8(ToLinearU16(byte) / kU16Max) != byte) {
            error = "sRGB byte " + std::to_string(b) + " does not survive u16 storage";
            return false;
        }
    }
    return true;
}

}
