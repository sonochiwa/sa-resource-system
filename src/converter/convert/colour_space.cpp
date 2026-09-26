#include "converter/convert/colour_space.h"

#include <algorithm>
#include <cmath>

namespace convert {

namespace {

constexpr double kByteMax = 255.0;
constexpr double kU16Max = 65535.0;
constexpr double kLinearThreshold = 0.04045;
constexpr double kEncodedThreshold = 0.0031308;
constexpr double kLinearSlope = 12.92;
constexpr double kOffset = 0.055;
constexpr double kGamma = 2.4;

}

double ToLinear(uint8_t srgb) {
    const double c = srgb / kByteMax;
    return c <= kLinearThreshold ? c / kLinearSlope
                                 : std::pow((c + kOffset) / (1.0 + kOffset), kGamma);
}

uint8_t ToSrgb8(double linear) {
    const double v = std::clamp(linear, 0.0, 1.0);
    const double s = v <= kEncodedThreshold ? kLinearSlope * v
                                            : (1.0 + kOffset) * std::pow(v, 1.0 / kGamma) - kOffset;
    return static_cast<uint8_t>(std::clamp(std::round(s * kByteMax), 0.0, kByteMax));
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
