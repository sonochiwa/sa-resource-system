#include "converter/verify/anim_key_compare.h"

#include "converter/convert/anim_keys.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace verify {

namespace {

constexpr double kRotationTolerance = 1e-4;
constexpr double kVectorTolerance = 1e-4;
// Examples printed per kind of difference.
constexpr size_t kReportedExamples = 3;

std::string Number(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%g", value);
    return buffer;
}

double Length(const double* q) {
    return std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
}

// Largest component difference of two rotations, q and -q being the same rotation.
double RotationDifference(const formats::Quat& a, const formats::Quat& b) {
    const double qa[4] = {a.x, a.y, a.z, a.w};
    const double qb[4] = {b.x, b.y, b.z, b.w};
    const double la = Length(qa);
    const double lb = Length(qb);
    double same = 0.0;
    double opposite = 0.0;
    for (int i = 0; i < 4; ++i) {
        same = std::max(same, std::fabs(qa[i] / la - qb[i] / lb));
        opposite = std::max(opposite, std::fabs(qa[i] / la + qb[i] / lb));
    }
    return std::min(same, opposite);
}

double VectorDifference(const formats::Vec3& a, const formats::Vec3& b) {
    return std::max({std::fabs(static_cast<double>(a.x) - b.x),
                     std::fabs(static_cast<double>(a.y) - b.y),
                     std::fabs(static_cast<double>(a.z) - b.z)});
}

double KeyDifference(const ChannelCheck& check, KeyPath path, const float* value,
                     const formats::IfpKeyFrame& frame) {
    if (path == KeyPath::Rotation) {
        return RotationDifference(convert::RotationFromGltf(value),
                                  convert::EngineRotation(frame.rotation, check.anpk));
    }
    if (path == KeyPath::Translation) {
        return VectorDifference(convert::TranslationFromGltf(value), frame.translation);
    }
    const formats::Vec3 one{1.0f, 1.0f, 1.0f};
    return VectorDifference(convert::ScaleFromGltf(value),
                            check.sequence->hasScale ? frame.scale : one);
}

double& LargestDifference(AnimationReport& report, KeyPath path) {
    return path == KeyPath::Rotation ? report.maxRotation : report.maxVector;
}

// Blender writes a one-key channel as several keys of that value.
bool IsExpandedSingleKey(const ChannelCheck& check, KeyPath path, const ChannelKeys& channel,
                         AnimationReport& report) {
    const std::vector<ExpectedKey>& expected = *check.expected;
    if (expected.size() != 1 || channel.times.size() < 2) {
        return false;
    }
    double largest = 0.0;
    for (size_t i = 0; i < channel.times.size(); ++i) {
        largest = std::max(largest, KeyDifference(check, path,
                                                  channel.values.data() + i * channel.components,
                                                  *expected[0].frame));
    }
    if (largest > kVectorTolerance || channel.times[0] != expected[0].time) {
        return false;
    }
    LargestDifference(report, path) = std::max(LargestDifference(report, path), largest);
    ++report.expandedSingleKeys;
    return true;
}

}

void AnimationReport::Problem(const std::string& kind, const std::string& text) {
    auto& entry = problems[kind];
    if (entry.second.size() < kReportedExamples) {
        entry.second.push_back(text);
    }
    ++entry.first;
    ++problemCount;
}

std::vector<ExpectedKey> ExpectedKeys(const formats::IfpSequence& sequence,
                                      AnimationReport& report) {
    std::vector<ExpectedKey> keys;
    float first = 0.0f;
    for (const formats::IfpKeyFrame& frame : sequence.frames) {
        if (!convert::IsPlayableKey(frame, sequence)) {
            ++report.droppedKeys;
            continue;
        }
        const bool isFirst = keys.empty();
        if (isFirst) {
            first = frame.time;
            report.shiftedSequences += first != 0.0f ? 1 : 0;
        }
        bool raised = false;
        const float time = convert::PlaybackTime(frame.time, first, isFirst,
                                                 isFirst ? 0.0f : keys.back().time, raised);
        if (raised) {
            ++report.raisedTimes;
            report.maxRaise = std::max(report.maxRaise, static_cast<double>(time) -
                                                            (frame.time - first));
        }
        keys.push_back({time, &frame});
    }
    return keys;
}

bool IsRestChannel(const ChannelKeys& channel, KeyPath path, const float* rest) {
    for (size_t i = 0; i + channel.components <= channel.values.size();
         i += channel.components) {
        const float* value = channel.values.data() + i;
        double difference = 0.0;
        if (path == KeyPath::Rotation) {
            difference = RotationDifference(convert::RotationFromGltf(value),
                                            convert::RotationFromGltf(rest));
        } else if (path == KeyPath::Translation) {
            difference = VectorDifference(convert::TranslationFromGltf(value),
                                          convert::TranslationFromGltf(rest));
        } else {
            difference = VectorDifference(convert::ScaleFromGltf(value),
                                          convert::ScaleFromGltf(rest));
        }
        if (difference > kVectorTolerance) {
            return false;
        }
    }
    return true;
}

void CompareChannel(const ChannelCheck& check, KeyPath path, const ChannelKeys& channel,
                    AnimationReport& report) {
    const std::vector<ExpectedKey>& expected = *check.expected;
    if (path == KeyPath::Rotation) {
        report.keys += expected.size();
    }
    if (IsExpandedSingleKey(check, path, channel, report)) {
        return;
    }
    if (channel.times.size() != expected.size()) {
        report.Problem("key count", check.label + ": " + std::to_string(channel.times.size()) +
                                        " keys, the IFP plays " + std::to_string(expected.size()));
        return;
    }
    const double tolerance = path == KeyPath::Rotation ? kRotationTolerance : kVectorTolerance;
    for (size_t i = 0; i < expected.size(); ++i) {
        const double timeDifference =
            std::fabs(static_cast<double>(channel.times[i]) - expected[i].time);
        report.maxTime = std::max(report.maxTime, timeDifference);
        if (timeDifference != 0.0) {
            report.Problem("key time", check.label + ": key " + std::to_string(i) +
                                           " time differs by " + Number(timeDifference) + " s");
        }
        const double difference = KeyDifference(
            check, path, channel.values.data() + i * channel.components, *expected[i].frame);
        LargestDifference(report, path) = std::max(LargestDifference(report, path), difference);
        if (difference > tolerance) {
            report.Problem("key value", check.label + ": key " + std::to_string(i) +
                                            " differs by " + Number(difference));
        }
    }
}

}
