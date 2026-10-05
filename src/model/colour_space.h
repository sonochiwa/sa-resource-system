#pragma once

#include <cstdint>

// The sRGB transfer function of format.md 5.7, shared by the plugin, its
// shaders' inputs and the converter: the game stores sRGB bytes, glTF
// colours are linear.
namespace model {

// Linear value of an sRGB-encoded value: 0 below 0, and values above 1, such
// as a bright light colour, on the same curve.
double SrgbToLinear(double encoded);

// sRGB-encoded value of a linear one, clamped to [0, 1].
double LinearToSrgb(double linear);

// sRGB byte of a linear colour value (format.md 5.7): clamped, encoded and
// rounded half away from zero. Exact for every byte stored as float or
// normalized u16.
uint8_t ToSrgb8(double linear);

// Byte of an alpha or other linear value: round(v x 255), clamped.
uint8_t ToByte(double value);

}  // namespace model
