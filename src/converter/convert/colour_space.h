#pragma once

#include <cstdint>
#include <string>

// The converter's side of the sRGB transfer function (model/colour_space.h,
// format.md 5.7). Vanilla colour bytes are sRGB; glTF colours are linear.
namespace convert {

// Linear value of an sRGB byte, in double precision.
double ToLinear(uint8_t srgb);

// sRGB byte of a linear value, clamped and rounded half away from zero.
uint8_t ToSrgb8(double linear);

// Normalized u16 of the linear value of an sRGB byte.
uint16_t ToLinearU16(uint8_t srgb);

// Checks ToSrgb8(ToLinear(b)) == b for all 256 bytes through float32 and
// through normalized u16 storage. On failure `error` names the first byte.
bool CheckColourRoundTrip(std::string& error);

}
