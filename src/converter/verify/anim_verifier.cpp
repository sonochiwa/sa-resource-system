#include "converter/verify/anim_verifier.h"

#include "converter/ascii_text.h"
#include "converter/convert/anim_command.h"
#include "converter/convert/anim_keys.h"
#include "converter/convert/anim_library.h"
#include "converter/file_io.h"
#include "converter/formats/ifp.h"
#include "converter/gltf/glb_reader.h"
#include "converter/json_reader.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace verify {

namespace {

constexpr double kRotationTolerance = 1e-4;
constexpr double kVectorTolerance = 1e-4;
// Examples printed per kind of difference.
constexpr size_t kReportedExamples = 3;

struct NodeBinding {
    int32_t boneId = -1;
    // Lower case, without the ".NNN" suffix Blender adds to duplicate names.
    std::string name;
};

struct Report {
    size_t clips = 0;
    size_t channels = 0;
    size_t keys = 0;
    size_t droppedKeys = 0;
    size_t raisedTimes = 0;
    size_t shiftedSequences = 0;
    size_t addedChannels = 0;
    size_t supersededSequences = 0;
    size_t expandedSingleKeys = 0;
    double maxTime = 0.0;
    double maxRaise = 0.0;
    double maxRotation = 0.0;
    double maxVector = 0.0;
    size_t problemCount = 0;
    // Unexplained differences by kind: count and the first examples.
    std::map<std::string, std::pair<size_t, std::vector<std::string>>> problems;

    void Problem(const std::string& kind, const std::string& text) {
        auto& entry = problems[kind];
        if (entry.second.size() < kReportedExamples) {
            entry.second.push_back(text);
        }
        ++entry.first;
        ++problemCount;
    }
};

std::string Number(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%g", value);
    return buffer;
}

struct ExpectedKey {
    float time = 0.0f;
    const formats::IfpKeyFrame* frame = nullptr;
};

struct Channel {
    std::vector<float> times;
    std::vector<float> values;
    size_t components = 0;
};

std::string BaseName(const char* name) {
    std::string text = name != nullptr ? name : "";
    const size_t dot = text.find_last_of('.');
    if (dot != std::string::npos && dot + 4 == text.size() &&
        std::all_of(text.begin() + static_cast<std::ptrdiff_t>(dot) + 1, text.end(),
                    [](char c) { return c >= '0' && c <= '9'; })) {
        text.resize(dot);
    }
    return ToLowerAscii(text);
}

NodeBinding ReadBinding(const cgltf_node& node) {
    NodeBinding binding;
    binding.name = BaseName(node.name);
    JsonValue extras;
    std::string error;
    if (node.extras.data != nullptr && ParseJson(node.extras.data, extras, error)) {
        const JsonValue* gtasa = extras.Find("gtasa");
        if (gtasa != nullptr && gtasa->IsObject()) {
            binding.boneId = static_cast<int32_t>(gtasa->NumberOr("boneId", -1.0));
        }
    }
    return binding;
}

// The last sequence bound to the node: the engine lets a later sequence for a
// frame replace an earlier one.
int FindSequence(const formats::IfpClip& clip, const NodeBinding& binding) {
    int found = -1;
    for (size_t i = 0; i < clip.sequences.size(); ++i) {
        const formats::IfpSequence& sequence = clip.sequences[i];
        const bool match =
            binding.boneId >= 0
                ? sequence.boneTag == binding.boneId
                : sequence.boneTag == -1 && ToLowerAscii(sequence.name) == binding.name;
        found = match ? static_cast<int>(i) : found;
    }
    return found;
}

bool IsSuperseded(const formats::IfpClip& clip, size_t index) {
    const formats::IfpSequence& sequence = clip.sequences[index];
    for (size_t i = index + 1; i < clip.sequences.size(); ++i) {
        const formats::IfpSequence& later = clip.sequences[i];
        const bool same = sequence.boneTag != -1
                              ? later.boneTag == sequence.boneTag
                              : later.boneTag == -1 &&
                                    ToLowerAscii(later.name) == ToLowerAscii(sequence.name);
        if (same) {
            return true;
        }
    }
    return false;
}

std::vector<ExpectedKey> ExpectedKeys(const formats::IfpSequence& sequence, Report& report) {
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

Channel ReadChannel(const cgltf_animation_channel& channel) {
    Channel result;
    size_t components = 0;
    result.times = gltf::ReadFloats(channel.sampler->input, components);
    result.values = gltf::ReadFloats(channel.sampler->output, result.components);
    return result;
}

double Length(const double* q) {
    return std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
}

// Largest component difference of two rotations, q and -q being the same rotation.
double RotationDifference(const formats::Quat& a, const formats::Quat& b) {
    double qa[4] = {a.x, a.y, a.z, a.w};
    double qb[4] = {b.x, b.y, b.z, b.w};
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

// Blender writes a constant channel with the rest value for every bone of an action.
bool IsRestChannel(const Channel& channel, const cgltf_animation_channel& source) {
    const cgltf_node& node = *source.target_node;
    for (size_t i = 0; i + channel.components <= channel.values.size();
         i += channel.components) {
        const float* value = channel.values.data() + i;
        double difference = 0.0;
        if (source.target_path == cgltf_animation_path_type_rotation) {
            const float identity[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            const float* rest = node.has_rotation ? node.rotation : identity;
            difference = RotationDifference(convert::RotationFromGltf(value),
                                            convert::RotationFromGltf(rest));
        } else if (source.target_path == cgltf_animation_path_type_translation) {
            const float zero[3] = {0.0f, 0.0f, 0.0f};
            const float* rest = node.has_translation ? node.translation : zero;
            difference = VectorDifference(convert::TranslationFromGltf(value),
                                          convert::TranslationFromGltf(rest));
        } else if (source.target_path == cgltf_animation_path_type_scale) {
            const float one[3] = {1.0f, 1.0f, 1.0f};
            const float* rest = node.has_scale ? node.scale : one;
            difference = VectorDifference(convert::ScaleFromGltf(value),
                                          convert::ScaleFromGltf(rest));
        } else {
            return false;
        }
        if (difference > kVectorTolerance) {
            return false;
        }
    }
    return true;
}

struct ChannelCheck {
    const formats::IfpSequence* sequence = nullptr;
    const std::vector<ExpectedKey>* expected = nullptr;
    bool anpk = false;
    std::string label;
};

double KeyDifference(const ChannelCheck& check, cgltf_animation_path_type path,
                     const float* value, const formats::IfpKeyFrame& frame) {
    if (path == cgltf_animation_path_type_rotation) {
        return RotationDifference(convert::RotationFromGltf(value),
                                  convert::EngineRotation(frame.rotation, check.anpk));
    }
    if (path == cgltf_animation_path_type_translation) {
        return VectorDifference(convert::TranslationFromGltf(value), frame.translation);
    }
    const formats::Vec3 one{1.0f, 1.0f, 1.0f};
    return VectorDifference(convert::ScaleFromGltf(value),
                            check.sequence->hasScale ? frame.scale : one);
}

double& LargestDifference(Report& report, cgltf_animation_path_type path) {
    return path == cgltf_animation_path_type_rotation ? report.maxRotation : report.maxVector;
}

// Blender writes a one-key channel as several keys of that value.
bool IsExpandedSingleKey(const ChannelCheck& check, cgltf_animation_path_type path,
                         const Channel& channel, Report& report) {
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

void CompareChannel(const ChannelCheck& check, cgltf_animation_path_type path,
                    const Channel& channel, Report& report) {
    const std::vector<ExpectedKey>& expected = *check.expected;
    if (path == cgltf_animation_path_type_rotation) {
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
    const double tolerance =
        path == cgltf_animation_path_type_rotation ? kRotationTolerance : kVectorTolerance;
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
bool HasNonUnitScale(const formats::IfpSequence& sequence) {
    return sequence.hasScale &&
           std::any_of(sequence.frames.begin(), sequence.frames.end(), [](const auto& frame) {
               return frame.scale.x != 1.0f || frame.scale.y != 1.0f || frame.scale.z != 1.0f;
           });
}

// Index of the path among rotation, translation and scale, or -1.
int PathSlot(cgltf_animation_path_type path) {
    switch (path) {
    case cgltf_animation_path_type_rotation:
        return 0;
    case cgltf_animation_path_type_translation:
        return 1;
    case cgltf_animation_path_type_scale:
        return 2;
    default:
        return -1;
    }
}

bool ExpectsPath(const formats::IfpSequence& sequence, int slot) {
    return slot == 0 || (slot == 1 && sequence.hasTranslation) ||
           (slot == 2 && HasNonUnitScale(sequence));
}

struct ClipContext {
    const cgltf_data* data = nullptr;
    const std::vector<NodeBinding>* bindings = nullptr;
    bool anpk = false;
};

void VerifyClip(const formats::IfpClip& clip, const cgltf_animation& animation,
                const ClipContext& context, Report& report) {
    static const char* const kPathNames[] = {"rotation", "translation", "scale"};
    std::vector<std::vector<ExpectedKey>> expected(clip.sequences.size());
    for (size_t s = 0; s < clip.sequences.size(); ++s) {
        if (IsSuperseded(clip, s)) {
            ++report.supersededSequences;
        } else {
            expected[s] = ExpectedKeys(clip.sequences[s], report);
        }
    }
    std::vector<std::array<bool, 3>> covered(clip.sequences.size(), {false, false, false});
    for (size_t c = 0; c < animation.channels_count; ++c) {
        const cgltf_animation_channel& source = animation.channels[c];
        ++report.channels;
        const size_t nodeIndex = static_cast<size_t>(source.target_node - context.data->nodes);
        const int slot = PathSlot(source.target_path);
        const int s = FindSequence(clip, (*context.bindings)[nodeIndex]);
        const std::string label = clip.name + "/" + (*context.bindings)[nodeIndex].name + " " +
                                  (slot >= 0 ? kPathNames[slot] : "weights");
        const Channel channel = ReadChannel(source);
        if (source.sampler->interpolation != cgltf_interpolation_type_linear) {
            report.Problem("interpolation", label + ": interpolation is not LINEAR");
        }
        if (s < 0 || slot < 0 || !ExpectsPath(clip.sequences[static_cast<size_t>(s)], slot)) {
            if (slot >= 0 && IsRestChannel(channel, source)) {
                ++report.addedChannels;
            } else {
                report.Problem("channel without sequence",
                               label + ": no IFP sequence animates this");
            }
            continue;
        }
        const size_t index = static_cast<size_t>(s);
        if (covered[index][static_cast<size_t>(slot)]) {
            report.Problem("duplicate channel", label + ": a second channel");
            continue;
        }
        covered[index][static_cast<size_t>(slot)] = true;
        ChannelCheck check;
        check.sequence = &clip.sequences[index];
        check.expected = &expected[index];
        check.anpk = context.anpk;
        check.label = label;
        CompareChannel(check, source.target_path, channel, report);
    }
    for (size_t s = 0; s < clip.sequences.size(); ++s) {
        for (int slot = 0; slot < 3 && !expected[s].empty(); ++slot) {
            if (ExpectsPath(clip.sequences[s], slot) && !covered[s][static_cast<size_t>(slot)]) {
                report.Problem("sequence without channel", clip.name + "/" +
                                                                 clip.sequences[s].name + " " +
                                                                 kPathNames[slot] + ": no channel");
            }
        }
    }
    ++report.clips;
}

bool HasPlayableKey(const formats::IfpClip& clip) {
    for (const formats::IfpSequence& sequence : clip.sequences) {
        for (const formats::IfpKeyFrame& frame : sequence.frames) {
            if (convert::IsPlayableKey(frame, sequence)) {
                return true;
            }
        }
    }
    return false;
}

void VerifyManifest(const std::filesystem::path& path, convert::AnimationOrigin origin,
                    Report& report) {
    std::vector<uint8_t> bytes;
    std::string error;
    JsonValue manifest;
    if (!ReadFileBytes(path, bytes, error) ||
        !ParseJson(std::string(bytes.begin(), bytes.end()), manifest, error)) {
        report.Problem("manifest", "asset.json: " + error);
        return;
    }
    const bool preload = origin == convert::AnimationOrigin::Preloaded;
    const bool cutscene = origin == convert::AnimationOrigin::Cutscene;
    if (manifest.StringOr("type", "") != "animationLibrary" ||
        manifest.NumberOr("formatVersion", 0.0) != 1.0 ||
        manifest.BoolOr("preload", false) != preload ||
        manifest.BoolOr("cutscene", false) != cutscene) {
        report.Problem("manifest", "asset.json: type, formatVersion, preload or cutscene is wrong");
    }
}

void VerifyDocument(const cgltf_data& data, const formats::IfpFile& ifp, Report& report) {
    std::vector<NodeBinding> bindings;
    for (size_t i = 0; i < data.nodes_count; ++i) {
        bindings.push_back(ReadBinding(data.nodes[i]));
    }
    std::map<std::string, const cgltf_animation*> animations;
    for (size_t i = 0; i < data.animations_count; ++i) {
        if (!animations.emplace(BaseName(data.animations[i].name), &data.animations[i]).second) {
            report.Problem("animation name", std::string("two animations are named ") +
                           (data.animations[i].name != nullptr ? data.animations[i].name : ""));
        }
    }
    ClipContext context;
    context.data = &data;
    context.bindings = &bindings;
    context.anpk = ifp.format == "ANPK";
    for (const formats::IfpClip& clip : ifp.clips) {
        const auto found = animations.find(ToLowerAscii(clip.name));
        if (found == animations.end()) {
            if (HasPlayableKey(clip)) {
                report.Problem("clip without animation", clip.name + ": no animation");
            }
            continue;
        }
        VerifyClip(clip, *found->second, context, report);
        animations.erase(found);
    }
    for (const auto& remaining : animations) {
        report.Problem("animation without clip",
                       "animation " + remaining.first + " matches no clip");
    }
}

void PrintReport(const std::string& label, const Report& report) {
    std::printf("%s: verified %zu clips, %zu channels, %zu keys; largest difference: time %g s, "
                "rotation %g, translation or scale %g m; explained: %zu unplayable keys dropped, "
                "%zu times raised by up to %g s, %zu sequences shifted, "
                "%zu sequences replaced by a later one, "
                "%zu constant rest channels added, %zu one-key channels written with more keys; "
                "%zu unexplained\n",
                label.c_str(), report.clips, report.channels, report.keys, report.maxTime,
                report.maxRotation, report.maxVector, report.droppedKeys, report.raisedTimes,
                report.maxRaise, report.shiftedSequences, report.supersededSequences,
                report.addedChannels, report.expandedSingleKeys, report.problemCount);
    for (const auto& [kind, entry] : report.problems) {
        std::printf("  difference: %zu x %s\n", entry.first, kind.c_str());
        for (const std::string& example : entry.second) {
            std::printf("    %s\n", example.c_str());
        }
    }
}

}

bool VerifyAnimationLibrary(convert::AnimationFiles& files,
                            const convert::AnimationSource& source,
                            const std::filesystem::path& outDir,
                            const std::filesystem::path& glbOverride) {
    const std::string label = std::string(convert::kAnimationsDir) + "/" + source.name;
    const std::filesystem::path directory = convert::AnimationLibraryDirectory(outDir, source.name);
    const std::filesystem::path path =
        glbOverride.empty() ? directory / std::filesystem::u8path(source.name + ".glb")
                            : glbOverride;
    std::vector<uint8_t> bytes;
    formats::IfpFile ifp;
    gltf::LoadedGlb glb;
    std::string error;
    if (!files.Read(source, bytes, error) || !glb.Load(path, error)) {
        std::printf("%s: FAILED: %s\n", label.c_str(), error.c_str());
        return false;
    }
    const formats::ParseStatus status = formats::ParseIfp({bytes.data(), bytes.size()}, ifp);
    if (!status.Ok()) {
        std::printf("%s: FAILED: %s: %s\n", label.c_str(), source.location.c_str(),
                    status.message.c_str());
        return false;
    }
    Report report;
    if (glbOverride.empty()) {
        VerifyManifest(directory / "asset.json", source.origin, report);
    }
    VerifyDocument(*glb.Data(), ifp, report);
    PrintReport(label, report);
    return report.problemCount == 0;
}

int VerifyAnimationAssets(const convert::AssetOptions& options) {
    convert::AnimationFiles files;
    std::vector<const convert::AnimationSource*> selected;
    std::string error;
    if (!files.Open(options.gameDir, error) ||
        !convert::SelectAnimationSources(files, options, selected, error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const convert::AnimationSource* source : selected) {
        if (!VerifyAnimationLibrary(files, *source, options.outDir, options.glbOverride)) {
            ++failures;
        }
    }
    std::printf("%zu animation librar%s verified, %d with differences\n", selected.size(),
                selected.size() == 1 ? "y" : "ies", failures);
    return failures;
}

}
