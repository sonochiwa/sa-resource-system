#include "converter/convert/anim_keys.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace convert {

namespace {

// Squared quaternion lengths below this carry no direction.
constexpr double kMinimumLengthSquared = 1e-12;
// Gap given to a key that is not after the previous one: far below a rendered
// frame, and above the 0.01 frames (0.42 ms at 24 fps) within which Blender
// merges the keys of an imported curve.
constexpr float kRaisedKeyGap = 1e-3f;

bool Finite(const formats::Vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool IsUnitScale(const formats::Vec3& scale) {
    return scale.x == 1.0f && scale.y == 1.0f && scale.z == 1.0f;
}

formats::Quat Normalised(const formats::Quat& rotation, double& length) {
    length = std::sqrt(static_cast<double>(rotation.x) * rotation.x +
                       static_cast<double>(rotation.y) * rotation.y +
                       static_cast<double>(rotation.z) * rotation.z +
                       static_cast<double>(rotation.w) * rotation.w);
    formats::Quat result;
    result.x = static_cast<float>(rotation.x / length);
    result.y = static_cast<float>(rotation.y / length);
    result.z = static_cast<float>(rotation.z / length);
    result.w = static_cast<float>(rotation.w / length);
    return result;
}

void Append(std::vector<float>& target, const float* values, size_t count) {
    target.insert(target.end(), values, values + count);
}

}

formats::Quat EngineRotation(const formats::Quat& stored, bool anpk) {
    if (!anpk) {
        return stored;
    }
    formats::Quat result = stored;
    result.x = -stored.x;
    result.y = -stored.y;
    result.z = -stored.z;
    return result;
}

bool IsPlayableKey(const formats::IfpKeyFrame& frame, const formats::IfpSequence& sequence) {
    const formats::Quat& q = frame.rotation;
    if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) ||
        !std::isfinite(q.w) || !std::isfinite(frame.time)) {
        return false;
    }
    const double lengthSquared = static_cast<double>(q.x) * q.x + static_cast<double>(q.y) * q.y +
                                 static_cast<double>(q.z) * q.z + static_cast<double>(q.w) * q.w;
    if (lengthSquared < kMinimumLengthSquared) {
        return false;
    }
    return (!sequence.hasTranslation || Finite(frame.translation)) &&
           (!sequence.hasScale || Finite(frame.scale));
}

std::array<float, 4> RotationToGltf(const formats::Quat& rotation) {
    return {rotation.x, rotation.z, -rotation.y, rotation.w};
}

formats::Quat RotationFromGltf(const float* rotation) {
    formats::Quat result;
    result.x = rotation[0];
    result.y = -rotation[2];
    result.z = rotation[1];
    result.w = rotation[3];
    return result;
}

std::array<float, 3> TranslationToGltf(const formats::Vec3& translation) {
    return {translation.x, translation.z, -translation.y};
}

formats::Vec3 TranslationFromGltf(const float* translation) {
    return {translation[0], -translation[2], translation[1]};
}

std::array<float, 3> ScaleToGltf(const formats::Vec3& scale) {
    return {scale.x, scale.z, scale.y};
}

formats::Vec3 ScaleFromGltf(const float* scale) {
    return {scale[0], scale[2], scale[1]};
}

float PlaybackTime(float stored, float first, bool isFirst, float previous, bool& raised) {
    raised = false;
    if (isFirst) {
        return 0.0f;
    }
    // The engine turns key times into deltas and starts every sequence at its
    // first key, so the first key's own time only shifts the sequence.
    const float time = stored - first;
    if (time > previous) {
        return time;
    }
    // glTF needs strictly increasing times. Equal times hold two values at one
    // instant and cutscene files step back by up to 0.021 s; keeping both keys
    // just apart keeps every stored value.
    raised = true;
    return std::max(previous + kRaisedKeyGap,
                    std::nextafter(previous, std::numeric_limits<float>::infinity()));
}

AnimationKeys ConvertKeys(const formats::IfpSequence& sequence, bool anpk,
                          KeyAdjustments& adjustments) {
    AnimationKeys keys;
    bool hasScale = false;
    for (const formats::IfpKeyFrame& frame : sequence.frames) {
        hasScale = hasScale || (sequence.hasScale && !IsUnitScale(frame.scale));
    }
    float first = 0.0f;
    formats::Quat previousRotation;
    for (const formats::IfpKeyFrame& frame : sequence.frames) {
        if (!IsPlayableKey(frame, sequence)) {
            ++adjustments.invalidKeys;
            continue;
        }
        const bool isFirst = keys.times.empty();
        if (isFirst) {
            first = frame.time;
            keys.start = first;
            adjustments.shiftedSequences += first != 0.0f ? 1 : 0;
        }
        bool raised = false;
        keys.times.push_back(PlaybackTime(frame.time, first, isFirst,
                                          isFirst ? 0.0f : keys.times.back(), raised));
        adjustments.raisedTimes += raised ? 1 : 0;
        double length = 1.0;
        formats::Quat rotation = Normalised(EngineRotation(frame.rotation, anpk), length);
        adjustments.normalisedRotations += std::fabs(length - 1.0) > kReportedLengthError ? 1 : 0;
        const float dot = rotation.x * previousRotation.x + rotation.y * previousRotation.y +
                          rotation.z * previousRotation.z + rotation.w * previousRotation.w;
        // The engine removes these flips on load, so interpolation takes the short way.
        if (!isFirst && dot < 0.0f) {
            rotation = {-rotation.x, -rotation.y, -rotation.z, -rotation.w};
        }
        previousRotation = rotation;
        Append(keys.rotations, RotationToGltf(rotation).data(), 4);
        if (sequence.hasTranslation) {
            Append(keys.translations, TranslationToGltf(frame.translation).data(), 3);
        }
        if (hasScale) {
            Append(keys.scales, ScaleToGltf(frame.scale).data(), 3);
        }
    }
    adjustments.keys += keys.times.size();
    return keys;
}

}
