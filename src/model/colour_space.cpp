#include "model/colour_space.h"

#include <algorithm>
#include <cmath>

namespace model {
namespace {

constexpr double kByteMax = 255.0;
constexpr double kEncodedThreshold = 0.0031308;
constexpr double kLinearSlope = 12.92;
constexpr double kOffset = 0.055;
constexpr double kGamma = 2.4;

}  // namespace

uint8_t ToSrgb8(double linear) {
    const double v = std::clamp(linear, 0.0, 1.0);
    const double s = v <= kEncodedThreshold
                         ? kLinearSlope * v
                         : (1.0 + kOffset) * std::pow(v, 1.0 / kGamma) - kOffset;
    return ToByte(s);
}

uint8_t ToByte(double value) {
    return static_cast<uint8_t>(std::clamp(std::round(value * kByteMax), 0.0, kByteMax));
}

}  // namespace model
