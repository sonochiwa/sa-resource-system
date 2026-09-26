#pragma once

#include "converter/formats/ifp.h"

#include <array>
#include <cstddef>
#include <vector>

// Key frames of IFP sequences as the engine plays them, in glTF axes. The
// axis change is the one every converted node uses: GTA (x, y, z) = glTF
// (x, -z, y), applied to a bone's local frame as C * M * C^T, so a rotation
// quaternion (x, y, z, w) becomes (x, z, -y, w) and a translation (x, y, z)
// becomes (x, z, -y).
namespace convert {

struct AnimationKeys {
    // The stored time of the first playable key; times count from it.
    float start = 0.0f;
    // Seconds from the sequence's first key, strictly increasing.
    std::vector<float> times;
    // x, y, z, w per key; unit length, each in the hemisphere of the previous one.
    std::vector<float> rotations;
    // x, y, z per key; empty when the sequence has no translation.
    std::vector<float> translations;
    // x, y, z per key; empty unless some key has a scale other than one.
    std::vector<float> scales;
};

// What the conversion changed, summed over the sequences it saw.
struct KeyAdjustments {
    size_t keys = 0;
    // Keys dropped because a value is NaN or infinite, or the rotation has no length.
    size_t invalidKeys = 0;
    // Rotations whose length was off unit by more than kReportedLengthError.
    size_t normalisedRotations = 0;
    // Sequences whose first key is not at time zero; the engine plays them from it.
    size_t shiftedSequences = 0;
    // Keys at or before the previous key's time, moved 1 ms after it.
    size_t raisedTimes = 0;
};

constexpr float kReportedLengthError = 0.05f;

// The rotation the engine uses: ANPK files store the conjugate.
formats::Quat EngineRotation(const formats::Quat& stored, bool anpk);
// False when the key cannot be played: a NaN or infinite value, or a zero rotation.
bool IsPlayableKey(const formats::IfpKeyFrame& frame, const formats::IfpSequence& sequence);

std::array<float, 4> RotationToGltf(const formats::Quat& rotation);
formats::Quat RotationFromGltf(const float* rotation);
std::array<float, 3> TranslationToGltf(const formats::Vec3& translation);
formats::Vec3 TranslationFromGltf(const float* translation);
std::array<float, 3> ScaleToGltf(const formats::Vec3& scale);
formats::Vec3 ScaleFromGltf(const float* scale);

// The time the engine reaches a key at: its stored time minus the first
// playable key's time. A time not after previous is raised to just after it.
float PlaybackTime(float stored, float first, bool isFirst, float previous, bool& raised);

AnimationKeys ConvertKeys(const formats::IfpSequence& sequence, bool anpk,
                          KeyAdjustments& adjustments);

}
