#include "converter/verify/anim_verifier.h"

#include "anim/key_rules.h"
#include "anim/library.h"
#include "converter/ascii_text.h"
#include "converter/convert/anim_command.h"
#include "converter/convert/anim_library.h"
#include "converter/file_io.h"
#include "converter/formats/ifp.h"
#include "converter/gltf/glb_reader.h"
#include "converter/json_reader.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace verify {

namespace {

constexpr size_t kExamples = 3;

struct Report {
    size_t clips = 0;
    size_t channels = 0;
    size_t keys = 0;
    size_t storedTimes = 0;
    size_t storedValues = 0;
    size_t superseded = 0;
    size_t problemCount = 0;
    std::map<std::string, std::pair<size_t, std::vector<std::string>>> problems;

    void Problem(const std::string& kind, const std::string& text) {
        auto& entry = problems[kind];
        if (entry.second.size() < kExamples) {
            entry.second.push_back(text);
        }
        ++entry.first;
        ++problemCount;
    }
};

// The loader's binding of a node: its bone ID, else its name.
struct NodeBinding {
    int32_t boneId = -1;
    std::string name;
};

NodeBinding ReadBinding(const cgltf_node& node) {
    NodeBinding binding;
    binding.name = anim::BindingName(node.name);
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

bool Binds(const NodeBinding& binding, const formats::IfpSequence& sequence) {
    return binding.boneId >= 0 ? sequence.boneTag == binding.boneId
                               : sequence.boneTag == -1 &&
                                     ToLowerAscii(sequence.name) == ToLowerAscii(binding.name);
}

// The sequence of the clip the engine plays through the node, or -1.
int FindSequence(const formats::IfpClip& clip, const NodeBinding& binding) {
    for (size_t i = 0; i < clip.sequences.size(); ++i) {
        if (Binds(binding, clip.sequences[i]) && !formats::IsSuperseded(clip, i)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

size_t StoredEntries(const cgltf_animation_sampler& sampler, const char* key) {
    JsonValue extras;
    std::string error;
    if (sampler.extras.data == nullptr || !ParseJson(sampler.extras.data, extras, error)) {
        return 0;
    }
    const JsonValue* gtasa = extras.Find("gtasa");
    const JsonValue* list = gtasa != nullptr ? gtasa->Find(key) : nullptr;
    return list != nullptr && list->IsArray() ? list->items.size() : 0;
}

// The rules of glTF the converted data must keep: LINEAR keys at inputs that
// start at 0 and increase strictly, finite outputs, rotations of the length
// glTF-Validator accepts.
void CheckSampler(const cgltf_animation_channel& channel, size_t keys, const std::string& label,
                  Report& report) {
    const cgltf_animation_sampler& sampler = *channel.sampler;
    if (sampler.interpolation != cgltf_interpolation_type_linear) {
        report.Problem("interpolation", label + ": not LINEAR");
    }
    size_t components = 0;
    const std::vector<float> times = gltf::ReadFloats(sampler.input, components);
    const std::vector<float> values = gltf::ReadFloats(sampler.output, components);
    if (times.size() != keys || values.size() != keys * components) {
        report.Problem("key count", label + ": " + std::to_string(times.size()) +
                                        " keys, the IFP stores " + std::to_string(keys));
        return;
    }
    for (size_t i = 0; i < times.size(); ++i) {
        if (!std::isfinite(times[i]) || (i == 0 ? times[i] != 0.0f : times[i] <= times[i - 1])) {
            report.Problem("input time", label + ": key " + std::to_string(i));
        }
        const float* value = values.data() + i * components;
        bool finite = true;
        for (size_t c = 0; c < components; ++c) {
            finite = finite && std::isfinite(value[c]);
        }
        if (!finite || (components == 4 && !anim::IsGltfRotation(value))) {
            report.Problem("output value", label + ": key " + std::to_string(i));
        }
    }
    report.storedTimes += StoredEntries(sampler, "storedTimes");
    report.storedValues += StoredEntries(sampler, "storedValues");
}

// Index of the path among rotation and translation, or -1.
int PathSlot(cgltf_animation_path_type path) {
    switch (path) {
    case cgltf_animation_path_type_rotation:
        return 0;
    case cgltf_animation_path_type_translation:
        return 1;
    default:
        return -1;
    }
}

void VerifyClip(const formats::IfpClip& clip, const cgltf_animation& animation,
                const cgltf_data& data, const std::vector<NodeBinding>& bindings,
                Report& report) {
    static const char* const kPathNames[] = {"rotation", "translation"};
    std::vector<std::array<bool, 2>> covered(clip.sequences.size(), {false, false});
    for (size_t c = 0; c < animation.channels_count; ++c) {
        const cgltf_animation_channel& channel = animation.channels[c];
        ++report.channels;
        const NodeBinding& binding =
            bindings[static_cast<size_t>(channel.target_node - data.nodes)];
        const int slot = PathSlot(channel.target_path);
        const int s = FindSequence(clip, binding);
        const std::string label = clip.name + "/" + binding.name + " " +
                                  (slot >= 0 ? kPathNames[slot] : "channel");
        if (slot < 0) {
            report.Problem("channel the game cannot play", label);
            continue;
        }
        if (s < 0) {
            report.Problem("channel without sequence", label + ": no IFP sequence animates this");
            continue;
        }
        const formats::IfpSequence& sequence = clip.sequences[static_cast<size_t>(s)];
        bool& seen = covered[static_cast<size_t>(s)][static_cast<size_t>(slot)];
        if (seen || (slot == 1 && !sequence.hasTranslation)) {
            report.Problem("channel added", label);
            continue;
        }
        seen = true;
        report.keys += slot == 0 ? sequence.frames.size() : 0;
        CheckSampler(channel, sequence.frames.size(), label, report);
    }
    for (size_t s = 0; s < clip.sequences.size(); ++s) {
        const formats::IfpSequence& sequence = clip.sequences[s];
        if (formats::IsSuperseded(clip, s)) {
            ++report.superseded;
            continue;
        }
        const std::string label = clip.name + "/" + sequence.name;
        if (!covered[s][0] || covered[s][1] != sequence.hasTranslation) {
            report.Problem("sequence without channel", label);
        }
    }
    ++report.clips;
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
        report.Problem("manifest",
                       "asset.json: type, formatVersion, preload or cutscene is wrong");
    }
}

void VerifyDocument(const cgltf_data& data, const formats::IfpFile& ifp, Report& report) {
    std::vector<NodeBinding> bindings;
    for (size_t i = 0; i < data.nodes_count; ++i) {
        bindings.push_back(ReadBinding(data.nodes[i]));
    }
    std::map<std::string, const cgltf_animation*> animations;
    for (size_t i = 0; i < data.animations_count; ++i) {
        const std::string name = data.animations[i].name != nullptr ? data.animations[i].name : "";
        if (!animations.emplace(name, &data.animations[i]).second) {
            report.Problem("animation name", "two animations are named " + name);
        }
    }
    for (const formats::IfpClip& clip : ifp.clips) {
        const auto found = animations.find(clip.name);
        if (found == animations.end()) {
            report.Problem("clip without animation", clip.name);
            continue;
        }
        VerifyClip(clip, *found->second, data, bindings, report);
        animations.erase(found);
    }
    for (const auto& remaining : animations) {
        report.Problem("animation without clip",
                       "animation " + remaining.first + " matches no clip");
    }
}

void PrintReport(const std::string& label, const Report& report) {
    std::printf("%s: verified %zu clips, %zu channels, %zu keys; kept in extras: %zu times, "
                "%zu values; %zu superseded sequences left out; %zu problems\n",
                label.c_str(), report.clips, report.channels, report.keys, report.storedTimes,
                report.storedValues, report.superseded, report.problemCount);
    for (const auto& [kind, entry] : report.problems) {
        std::printf("  problem: %zu x %s\n", entry.first, kind.c_str());
        for (const std::string& example : entry.second) {
            std::printf("    %s\n", example.c_str());
        }
    }
}

void PrintTally(const char* kind, const RebuildTally& tally) {
    std::printf("%s: %zu sequences: %zu identical, %zu differ only where the engine reads "
                "nothing, %zu superseded, %zu differ\n",
                kind, tally.sequences, tally.identical, tally.unread, tally.superseded,
                tally.differing);
}

}

bool VerifyAnimationLibrary(convert::AnimationFiles& files,
                            const convert::AnimationSource& source,
                            const std::filesystem::path& outDir,
                            const std::filesystem::path& glbOverride, AnimationTotals& totals) {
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
    const bool cutscene = source.origin == convert::AnimationOrigin::Cutscene;
    std::vector<uint8_t> glbBytes;
    const bool rebuilt =
        ReadFileBytes(path, glbBytes, error) &&
        CheckRebuild(label, source.name, cutscene, glbBytes, ifp,
                     cutscene ? totals.cutscene : totals.other);
    return report.problemCount == 0 && rebuilt;
}

void PrintAnimationTotals(const AnimationTotals& totals) {
    PrintTally("cutscene libraries", totals.cutscene);
    PrintTally("other libraries", totals.other);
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
    AnimationTotals totals;
    for (const convert::AnimationSource* source : selected) {
        if (!VerifyAnimationLibrary(files, *source, options.outDir, options.glbOverride, totals)) {
            ++failures;
        }
    }
    PrintAnimationTotals(totals);
    std::printf("%zu animation librar%s verified, %d with differences\n", selected.size(),
                selected.size() == 1 ? "y" : "ies", failures);
    return failures;
}

}
