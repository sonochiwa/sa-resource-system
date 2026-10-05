#pragma once

#include <cstdint>

namespace model {

// sRGB byte of a linear colour value (format.md 5.7): clamped, encoded and
// rounded half away from zero. Exact for every byte stored as float or
// normalized u16.
uint8_t ToSrgb8(double linear);

// Byte of an alpha or other linear value: round(v x 255), clamped.
uint8_t ToByte(double value);

}  // namespace model
