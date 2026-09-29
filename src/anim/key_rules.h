#pragma once

#include "core/json.h"

#include <cstddef>

// The rules between a key of an animation library glb and the key the game
// stores (format.md 12), shared by the loader, the converter and the
// verifier so that each exists once.
namespace anim {

// glTF (x, y, z) is GTA (x, -z, y). A bone's local rotation (x, y, z, w) and
// translation (x, y, z) change alike; the first three components move and
// the fourth, when there is one, stays. Exact for every float.
void ToGltfAxes(const float* gta, size_t components, float* gltf);
void FromGltfAxes(const float* gltf, size_t components, float* gta);

// True when a glTF rotation output may hold the value: finite, with a length
// within 0.00769 of one, the limit glTF-Validator accepts
// (unitLengthThresholdVec4), which covers the stored 16-bit rotations.
bool IsGltfRotation(const float* q);

// True when rotation b is in the other hemisphere of rotation a (their dot
// product is negative); the loader negates such a key unless the glb stores it.
bool OtherHemisphere(const float* a, const float* b);

// The stored time of a key the glb does not store: the sampler's start plus
// the key's input time.
float StoredTime(float input, float start);

// A float of an extras.gtasa.storedTimes or storedValues entry: a JSON
// number, or for a value a number cannot carry exactly (not finite or
// subnormal) "0x" and the eight hexadecimal digits of its bits.
bool ReadStoredFloat(const core::JsonValue& value, float& out);

}  // namespace anim
