#include "anim/library.h"

#include "anim/channel_keys.h"
#include "anim/key_rules.h"
#include "core/json.h"

#include "cgltf.h"

#include <algorithm>
#include <cstring>
#include <string_view>

namespace anim {
namespace {

// The engine keeps clip names in 24 bytes; ANPK sequence names take 28.
constexpr size_t kMaxName = 23;
constexpr size_t kMaxSequenceName = 27;
// CAnimBlendSequence::m_FramesNum is 16 bits.
constexpr size_t kMaxKeys = 65535;

const char* ResultName(cgltf_result result) {
    switch (result) {
    case cgltf_result_data_too_short: return "data too short";
    case cgltf_result_unknown_format: return "not a glb file";
    case cgltf_result_invalid_json: return "invalid JSON";
    case cgltf_result_invalid_gltf: return "invalid glTF";
    case cgltf_result_out_of_memory: return "out of memory";
    case cgltf_result_legacy_gltf: return "glTF 1.0";
    default: return "cannot load";
    }
}

// The extras.gtasa object of an extras JSON text, or nullptr.
const core::JsonValue* Gtasa(const cgltf_extras& extras, core::JsonValue& document) {
    std::string error;
    if (!extras.data || !core::ParseJson(extras.data, std::strlen(extras.data), document, error)) {
        return nullptr;
    }
    const core::JsonValue* gtasa = document.Find("gtasa");
    return gtasa && gtasa->IsObject() ? gtasa : nullptr;
}

bool SameNameIgnoringCase(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               const auto lower = [](char c) {
                   return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
               };
               return lower(x) == lower(y);
           });
}

// The channels of one node inside a clip.
struct NodeChannels {
    const cgltf_node* node = nullptr;
    const cgltf_animation_sampler* rotation = nullptr;
    const cgltf_animation_sampler* translation = nullptr;
};

// True when a scale sampler holds exactly one throughout: every key one,
// and for CUBICSPLINE, whose keys are an in-tangent, the value and an
// out-tangent, every tangent zero.
bool HoldsUnitScale(const cgltf_animation_sampler& sampler) {
    const cgltf_accessor* output = sampler.output;
    if (!output || cgltf_num_components(output->type) != 3) {
        return false;
    }
    const bool cubic = sampler.interpolation == cgltf_interpolation_type_cubic_spline;
    for (cgltf_size i = 0; i < output->count; ++i) {
        const float expected = !cubic || i % 3 == 1 ? 1.0f : 0.0f;
        float scale[3] = {};
        cgltf_accessor_read_float(output, i, scale, 3);
        if (scale[0] != expected || scale[1] != expected || scale[2] != expected) {
            return false;
        }
    }
    return true;
}

// Groups the rotation and translation channels by node. The game has no
// scale keys (ANP3 frames hold none and CAnimManager::LoadAnimFile skips
// the scale of ANPK KRTS keys), so a scale channel other than one is an
// error; scale channels of one and morph weights, which animate the meshes
// a library does not load, are counted as ignored.
bool GroupChannels(const cgltf_animation& animation, std::vector<NodeChannels>& groups,
                   size_t& ignored, std::string& error) {
    for (cgltf_size i = 0; i < animation.channels_count; ++i) {
        const cgltf_animation_channel& channel = animation.channels[i];
        if (!channel.target_node || !channel.sampler) {
            continue;
        }
        if (channel.target_path == cgltf_animation_path_type_scale &&
            !HoldsUnitScale(*channel.sampler)) {
            error = "node " + BindingName(channel.target_node->name) +
                    " has scale keys other than 1; the game plays no scale";
            return false;
        }
        const bool rotation = channel.target_path == cgltf_animation_path_type_rotation;
        const bool translation = channel.target_path == cgltf_animation_path_type_translation;
        if (!rotation && !translation) {
            ++ignored;
            continue;
        }
        auto found = std::find_if(groups.begin(), groups.end(), [&](const NodeChannels& group) {
            return group.node == channel.target_node;
        });
        if (found == groups.end()) {
            groups.push_back({channel.target_node});
            found = groups.end() - 1;
        }
        (rotation ? found->rotation : found->translation) = channel.sampler;
    }
    return true;
}

void BindSequence(const cgltf_node& node, Sequence& sequence) {
    sequence.name = BindingName(node.name);
    core::JsonValue document;
    if (const core::JsonValue* gtasa = Gtasa(node.extras, document)) {
        const core::JsonValue* boneId = gtasa->Find("boneId");
        if (boneId && boneId->IsNumber()) {
            sequence.boneTag = static_cast<int32_t>(boneId->AsNumber(-1.0));
        }
    }
}

// The rotation of a key the glb does not store. q and -q are one rotation,
// and an editor may store either (Blender flips some). The engine removes
// such flips when it uncompresses a clip, but a cutscene plays its clips
// compressed (CCutsceneMgr::SetCutsceneAnim) with the angle between the keys
// as stored, so the key is put in the hemisphere of the one before, where
// the vanilla packages keep their keys; the few they keep in the other one
// are stored keys.
void PlayedRotation(const ChannelKeys* rotation, const float* rest, float time,
                    const Key* previous, Key& key) {
    float value[4] = {rest[0], rest[1], rest[2], rest[3]};
    if (rotation) {
        SampleRotation(*rotation, time, value);
    }
    FromGltfAxes(value, 4, key.rotation);
    if (previous && OtherHemisphere(previous->rotation, key.rotation)) {
        for (float& component : key.rotation) {
            component = -component;
        }
    }
}

// The key at one input time: the stored time and values of the keys at that
// time where extras.gtasa gives them, else the channels' values in GTA axes.
void ReadKey(const NodeChannels& group, const ChannelKeys& rotation,
             const ChannelKeys& translation, const float* rest, float time, const Key* previous,
             Key& key) {
    const int r = group.rotation ? KeyAt(rotation, time) : -1;
    const int t = group.translation ? KeyAt(translation, time) : -1;
    const size_t ri = static_cast<size_t>(r);
    const size_t ti = static_cast<size_t>(t);
    key.time = r >= 0 ? rotation.storedTimes[ri] : translation.storedTimes[ti];
    if (r >= 0 && rotation.hasStored[ri]) {
        FromGltfAxes(rotation.stored.data() + ri * 4, 4, key.rotation);
    } else {
        PlayedRotation(group.rotation ? &rotation : nullptr, rest, time, previous, key);
    }
    if (!group.translation) {
        return;
    }
    float value[3] = {};
    if (t >= 0 && translation.hasStored[ti]) {
        std::copy_n(translation.stored.data() + ti * 3, 3, value);
    } else {
        SampleVector(translation, time, value);
    }
    FromGltfAxes(value, 3, key.translation);
}

bool ReadSequence(const NodeChannels& group, Sequence& sequence, std::string& error) {
    BindSequence(*group.node, sequence);
    if (sequence.name.size() > kMaxSequenceName) {
        error = "node name " + sequence.name + " is longer than 27 characters";
        return false;
    }
    ChannelKeys rotation;
    ChannelKeys translation;
    core::JsonValue rotationExtras;
    core::JsonValue translationExtras;
    if (group.rotation &&
        !ReadChannel(*group.rotation, 4, Gtasa(group.rotation->extras, rotationExtras),
                     rotation, error)) {
        return false;
    }
    if (group.translation &&
        !ReadChannel(*group.translation, 3, Gtasa(group.translation->extras, translationExtras),
                     translation, error)) {
        return false;
    }
    const std::vector<float> times = MergedTimes(group.rotation ? &rotation : nullptr,
                                                 group.translation ? &translation : nullptr);
    if (times.size() > kMaxKeys) {
        error = sequence.name + ": more than 65535 keys";
        return false;
    }
    float rest[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    if (group.node->has_rotation) {
        std::copy(group.node->rotation, group.node->rotation + 4, rest);
    }
    sequence.translation = group.translation != nullptr;
    sequence.keys.resize(times.size());
    for (size_t i = 0; i < times.size(); ++i) {
        ReadKey(group, rotation, translation, rest, times[i],
                i > 0 ? &sequence.keys[i - 1] : nullptr, sequence.keys[i]);
    }
    return true;
}

bool ReadClip(const cgltf_animation& animation, Library& library, std::string& error) {
    Clip clip;
    clip.name = animation.name ? animation.name : "";
    if (clip.name.empty() || clip.name.size() > kMaxName) {
        error = "animation name \"" + clip.name + "\" is empty or longer than 23 characters";
        return false;
    }
    for (const Clip& other : library.clips) {
        if (SameNameIgnoringCase(other.name, clip.name)) {
            error = "two animations are named " + clip.name;
            return false;
        }
    }
    core::JsonValue document;
    if (const core::JsonValue* gtasa = Gtasa(animation.extras, document)) {
        clip.uncompressed = !gtasa->BoolOr("compressed", true);
    }
    std::vector<NodeChannels> groups;
    if (!GroupChannels(animation, groups, library.ignoredChannels, error)) {
        error = clip.name + ": " + error;
        return false;
    }
    for (const NodeChannels& group : groups) {
        Sequence sequence;
        if (!ReadSequence(group, sequence, error)) {
            error = clip.name + ": " + error;
            return false;
        }
        clip.sequences.push_back(std::move(sequence));
    }
    library.clips.push_back(std::move(clip));
    return true;
}

// extras.gtasa.floatKeys of the node with role root.
bool ReadFloatKeys(const cgltf_data& data) {
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        core::JsonValue document;
        const core::JsonValue* gtasa = Gtasa(data.nodes[i].extras, document);
        if (gtasa && gtasa->StringOr("role", "") == "root") {
            return gtasa->BoolOr("floatKeys", false);
        }
    }
    return false;
}

bool HasExternalBuffer(const cgltf_data& data) {
    for (cgltf_size i = 0; i < data.buffers_count; ++i) {
        const char* uri = data.buffers[i].uri;
        if (uri && std::strncmp(uri, "data:", 5) != 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

std::string BindingName(const char* name) {
    std::string text = name ? name : "";
    const size_t dot = text.find_last_of('.');
    if (dot != std::string::npos && dot + 4 == text.size() &&
        std::all_of(text.begin() + static_cast<std::ptrdiff_t>(dot) + 1, text.end(),
                    [](char c) { return c >= '0' && c <= '9'; })) {
        text.resize(dot);
    }
    return text;
}

bool ReadLibrary(const uint8_t* bytes, size_t size, Library& library, std::string& error) {
    cgltf_options options = {};
    options.type = cgltf_file_type_glb;
    cgltf_data* data = nullptr;
    cgltf_result result = cgltf_parse(&options, bytes, size, &data);
    if (result == cgltf_result_success && HasExternalBuffer(*data)) {
        cgltf_free(data);
        error = "a buffer refers to another file";
        return false;
    }
    if (result == cgltf_result_success) {
        result = cgltf_load_buffers(&options, data, "");
    }
    if (result == cgltf_result_success) {
        result = cgltf_validate(data);
    }
    if (result != cgltf_result_success) {
        if (data) {
            cgltf_free(data);
        }
        error = ResultName(result);
        return false;
    }
    library.floatKeys = ReadFloatKeys(*data);
    bool ok = data->animations_count > 0;
    if (!ok) {
        error = "no animations";
    }
    for (cgltf_size i = 0; ok && i < data->animations_count; ++i) {
        ok = ReadClip(data->animations[i], library, error);
    }
    cgltf_free(data);
    return ok;
}

}  // namespace anim
