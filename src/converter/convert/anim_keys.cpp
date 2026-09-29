#include "converter/convert/anim_keys.h"

#include "anim/key_rules.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace convert {

namespace {

// Input gap given to a key whose stored time is not after the previous
// key's: far below a rendered frame, and above the 0.01 frames (0.42 ms at
// 24 fps) within which Blender merges the keys of an imported curve.
constexpr float kRaisedKeyGap = 1e-3f;

bool SameBits(float a, float b) {
    return std::memcmp(&a, &b, sizeof(float)) == 0;
}

bool IsUnitScale(const formats::Vec3& scale) {
    return scale.x == 1.0f && scale.y == 1.0f && scale.z == 1.0f;
}

// The input time of a key: its stored time counted from start, or just
// after the previous input when that is not later, since glTF inputs
// increase strictly.
float InputTime(float stored, float start, float previous, bool first) {
    if (first) {
        return 0.0f;
    }
    const float input = stored - start;
    if (std::isfinite(input) && input > previous) {
        return input;
    }
    return std::max(previous + kRaisedKeyGap,
                    std::nextafter(previous, std::numeric_limits<float>::infinity()));
}

// A glTF rotation for a stored one the output cannot hold: the stored one at
// unit length, or the fallback when it has no direction.
void UnitRotation(const float* stored, const float* fallback, float* out) {
    double squared = 0.0;
    bool finite = true;
    for (int i = 0; i < 4; ++i) {
        finite = finite && std::isfinite(stored[i]);
        squared += static_cast<double>(stored[i]) * stored[i];
    }
    if (!finite || squared == 0.0) {
        std::copy_n(fallback, 4, out);
        return;
    }
    const double length = std::sqrt(squared);
    for (int i = 0; i < 4; ++i) {
        out[i] = static_cast<float>(stored[i] / length);
    }
}

StoredKey Stored(size_t index, const float* values, size_t count) {
    StoredKey key;
    key.index = index;
    std::copy_n(values, count, key.values);
    return key;
}

struct Previous {
    float input = 0.0f;
    // The rotation the loader holds for the key, in GTA axes.
    float stored[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float translation[3] = {0.0f, 0.0f, 0.0f};
};

// The loader keeps a rotation of the glb and negates it when it is in the
// other hemisphere of the key before, so a stored rotation that is in the
// other hemisphere, like one the output cannot hold, is kept in extras.
void AddRotation(const formats::IfpKeyFrame& frame, size_t index, bool anpk,
                 Previous& previous, AnimationKeys& keys) {
    const formats::Quat engine = formats::EngineRotation(frame.rotation, anpk);
    const float stored[4] = {engine.x, engine.y, engine.z, engine.w};
    float gltf[4];
    anim::ToGltfAxes(stored, 4, gltf);
    const bool held = anim::IsGltfRotation(gltf);
    if (!held || (index > 0 && anim::OtherHemisphere(previous.stored, stored))) {
        keys.storedRotations.push_back(Stored(index, gltf, 4));
    }
    if (!held) {
        const float kept[4] = {gltf[0], gltf[1], gltf[2], gltf[3]};
        UnitRotation(kept, previous.rotation, gltf);
    }
    keys.rotations.insert(keys.rotations.end(), gltf, gltf + 4);
    std::copy_n(stored, 4, previous.stored);
    std::copy_n(gltf, 4, previous.rotation);
}

void AddTranslation(const formats::IfpKeyFrame& frame, size_t index, Previous& previous,
                    AnimationKeys& keys) {
    const float stored[3] = {frame.translation.x, frame.translation.y, frame.translation.z};
    float gltf[3];
    anim::ToGltfAxes(stored, 3, gltf);
    if (!std::isfinite(gltf[0]) || !std::isfinite(gltf[1]) || !std::isfinite(gltf[2])) {
        keys.storedTranslations.push_back(Stored(index, gltf, 3));
        std::copy_n(previous.translation, 3, gltf);
    }
    keys.translations.insert(keys.translations.end(), gltf, gltf + 3);
    std::copy_n(gltf, 3, previous.translation);
}

}

AnimationKeys ConvertKeys(const formats::IfpSequence& sequence, bool anpk,
                          KeyAdjustments& adjustments) {
    AnimationKeys keys;
    Previous previous;
    for (size_t index = 0; index < sequence.frames.size(); ++index) {
        const formats::IfpKeyFrame& frame = sequence.frames[index];
        if (index == 0) {
            keys.start = std::isfinite(frame.time) ? frame.time : 0.0f;
            adjustments.shiftedSequences += keys.start != 0.0f ? 1 : 0;
        }
        previous.input = InputTime(frame.time, keys.start, previous.input, index == 0);
        keys.times.push_back(previous.input);
        if (!SameBits(anim::StoredTime(previous.input, keys.start), frame.time)) {
            keys.storedTimes.push_back(Stored(index, &frame.time, 1));
        }
        AddRotation(frame, index, anpk, previous, keys);
        if (sequence.hasTranslation) {
            AddTranslation(frame, index, previous, keys);
        }
        adjustments.scaleKeys += sequence.hasScale && !IsUnitScale(frame.scale) ? 1 : 0;
    }
    adjustments.keys += keys.times.size();
    adjustments.storedTimes += keys.storedTimes.size();
    adjustments.storedRotations += keys.storedRotations.size();
    adjustments.storedTranslations += keys.storedTranslations.size();
    return keys;
}

}
