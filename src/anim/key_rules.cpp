#include "anim/key_rules.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace anim {
namespace {

// glTF-Validator (lib/src/errors.dart): slightly more than the error of a
// unit quaternion stored in signed 8-bit components.
constexpr double kUnitLengthLimit = 0.00769;
constexpr size_t kBitsTextSize = 10;

int HexDigit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

}  // namespace

void ToGltfAxes(const float* gta, size_t components, float* gltf) {
    const float y = gta[1];
    gltf[0] = gta[0];
    gltf[1] = gta[2];
    gltf[2] = -y;
    if (components == 4) {
        gltf[3] = gta[3];
    }
}

void FromGltfAxes(const float* gltf, size_t components, float* gta) {
    const float y = gltf[1];
    gta[0] = gltf[0];
    gta[1] = -gltf[2];
    gta[2] = y;
    if (components == 4) {
        gta[3] = gltf[3];
    }
}

bool IsGltfRotation(const float* q) {
    double squared = 0.0;
    for (int i = 0; i < 4; ++i) {
        if (!std::isfinite(q[i])) {
            return false;
        }
        squared += static_cast<double>(q[i]) * q[i];
    }
    return std::fabs(std::sqrt(squared) - 1.0) <= kUnitLengthLimit;
}

bool OtherHemisphere(const float* a, const float* b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0.0f;
}

float StoredTime(float input, float start) {
    return input + start;
}

bool ReadStoredFloat(const core::JsonValue& value, float& out) {
    if (value.IsNumber()) {
        out = static_cast<float>(value.AsNumber(0.0));
        return true;
    }
    const std::string text = value.AsString("");
    if (text.size() != kBitsTextSize || text[0] != '0' || text[1] != 'x') {
        return false;
    }
    uint32_t bits = 0;
    for (size_t i = 2; i < text.size(); ++i) {
        const int digit = HexDigit(text[i]);
        if (digit < 0) {
            return false;
        }
        bits = bits << 4 | static_cast<uint32_t>(digit);
    }
    std::memcpy(&out, &bits, sizeof(out));
    return true;
}

}  // namespace anim
