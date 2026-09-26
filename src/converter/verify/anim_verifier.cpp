#include "converter/verify/anim_verifier.h"

#include "converter/ascii_text.h"
#include "converter/convert/anim_command.h"
#include "converter/convert/anim_keys.h"
#include "converter/convert/anim_library.h"
#include "converter/file_io.h"
#include "converter/formats/ifp.h"
#include "converter/gltf/glb_reader.h"
#include "converter/json_reader.h"
#include "converter/verify/anim_key_compare.h"
#include "converter/verify/anim_rebuild.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace verify {

namespace {

struct NodeBinding {
    int32_t boneId = -1;
    // Lower case, without the ".NNN" suffix Blender adds to duplicate names.
    std::string name;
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


ChannelKeys ReadChannel(const cgltf_animation_channel& channel) {
    ChannelKeys result;
    size_t components = 0;
    result.times = gltf::ReadFloats(channel.sampler->input, components);
    result.values = gltf::ReadFloats(channel.sampler->output, result.components);
    return result;
}

// The node's rest value of a path in glTF axes; four floats cover every path.
std::array<float, 4> RestValue(const cgltf_node& node, KeyPath path) {
    if (path == KeyPath::Rotation) {
        return node.has_rotation
                   ? std::array<float, 4>{node.rotation[0], node.rotation[1], node.rotation[2],
                                          node.rotation[3]}
                   : std::array<float, 4>{0.0f, 0.0f, 0.0f, 1.0f};
    }
    if (path == KeyPath::Translation) {
        return node.has_translation ? std::array<float, 4>{node.translation[0],
                                                           node.translation[1],
                                                           node.translation[2], 0.0f}
                                    : std::array<float, 4>{};
    }
    return node.has_scale
               ? std::array<float, 4>{node.scale[0], node.scale[1], node.scale[2], 0.0f}
               : std::array<float, 4>{1.0f, 1.0f, 1.0f, 0.0f};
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
                const ClipContext& context, AnimationReport& report) {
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
        const ChannelKeys channel = ReadChannel(source);
        if (source.sampler->interpolation != cgltf_interpolation_type_linear) {
            report.Problem("interpolation", label + ": interpolation is not LINEAR");
        }
        if (s < 0 || slot < 0 || !ExpectsPath(clip.sequences[static_cast<size_t>(s)], slot)) {
            const KeyPath path = static_cast<KeyPath>(slot);
            if (slot >= 0 &&
                IsRestChannel(channel, path, RestValue(*source.target_node, path).data())) {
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
        CompareChannel(check, static_cast<KeyPath>(slot), channel, report);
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
                    AnimationReport& report) {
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
        report.Problem("manifest",
                       "asset.json: type, formatVersion, preload or cutscene is wrong");
    }
}

void VerifyDocument(const cgltf_data& data, const formats::IfpFile& ifp,
                    AnimationReport& report) {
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

void PrintReport(const std::string& label, const AnimationReport& report) {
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
    AnimationReport report;
    if (glbOverride.empty()) {
        VerifyManifest(directory / "asset.json", source.origin, report);
    }
    VerifyDocument(*glb.Data(), ifp, report);
    PrintReport(label, report);
    std::vector<uint8_t> glbBytes;
    const bool rebuilt = ReadFileBytes(path, glbBytes, error) &&
                         CheckRebuild(label, source.name,
                                      source.origin == convert::AnimationOrigin::Cutscene,
                                      glbBytes, ifp);
    return report.problemCount == 0 && rebuilt;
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
