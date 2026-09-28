#include "anim/library.h"

#include "anim/channel_keys.h"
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

// Blender appends .NNN to duplicate names; the engine never sees it.
std::string BaseName(const char* name) {
    std::string text = name ? name : "";
    const size_t dot = text.find_last_of('.');
    if (dot != std::string::npos && dot + 4 == text.size() &&
        std::all_of(text.begin() + static_cast<std::ptrdiff_t>(dot) + 1, text.end(),
                    [](char c) { return c >= '0' && c <= '9'; })) {
        text.resize(dot);
    }
    return text;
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
    // extras.gtasa.start of a sampler: the stored time of the sequence's first key.
    float start = 0.0f;
};

void ReadStart(const cgltf_animation_sampler& sampler, NodeChannels& target) {
    core::JsonValue document;
    if (const core::JsonValue* gtasa = Gtasa(sampler.extras, document)) {
        target.start = static_cast<float>(gtasa->NumberOr("start", target.start));
    }
}

std::vector<NodeChannels> GroupChannels(const cgltf_animation& animation, size_t& ignored) {
    std::vector<NodeChannels> groups;
    for (cgltf_size i = 0; i < animation.channels_count; ++i) {
        const cgltf_animation_channel& channel = animation.channels[i];
        if (!channel.target_node || !channel.sampler) {
            continue;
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
        ReadStart(*channel.sampler, *found);
    }
    return groups;
}

void BindSequence(const cgltf_node& node, Sequence& sequence) {
    sequence.name = BaseName(node.name);
    core::JsonValue document;
    if (const core::JsonValue* gtasa = Gtasa(node.extras, document)) {
        const core::JsonValue* boneId = gtasa->Find("boneId");
        if (boneId && boneId->IsNumber()) {
            sequence.boneTag = static_cast<int32_t>(boneId->AsNumber(-1.0));
        }
    }
}

// q and -q are one rotation, and an editor may store either (Blender flips
// some). The engine removes such flips from float clips when it loads them,
// but interpolates compressed keys with the angle between them as stored, so
// every key is put in the hemisphere of the one before, as the vanilla
// packages store them.
void AlignRotations(Sequence& sequence) {
    for (size_t i = 1; i < sequence.keys.size(); ++i) {
        float* q = sequence.keys[i].rotation;
        const float* previous = sequence.keys[i - 1].rotation;
        if (q[0] * previous[0] + q[1] * previous[1] + q[2] * previous[2] + q[3] * previous[3] <
            0.0f) {
            for (int c = 0; c < 4; ++c) {
                q[c] = -q[c];
            }
        }
    }
}

bool ReadSequence(const NodeChannels& group, Sequence& sequence, std::string& error) {
    BindSequence(*group.node, sequence);
    if (sequence.name.size() > kMaxSequenceName) {
        error = "node name " + sequence.name + " is longer than 27 characters";
        return false;
    }
    ChannelKeys rotation;
    ChannelKeys translation;
    if (group.rotation && !ReadChannel(*group.rotation, 4, rotation, error)) {
        return false;
    }
    if (group.translation && !ReadChannel(*group.translation, 3, translation, error)) {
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
        Key& key = sequence.keys[i];
        key.time = times[i] + group.start;
        float value[4] = {rest[0], rest[1], rest[2], rest[3]};
        if (group.rotation) {
            SampleRotation(rotation, times[i], value);
        }
        // glTF (x, y, z) is GTA (x, -z, y); a bone's local rotation and
        // translation change the same way.
        key.rotation[0] = value[0];
        key.rotation[1] = -value[2];
        key.rotation[2] = value[1];
        key.rotation[3] = value[3];
        if (group.translation) {
            SampleVector(translation, times[i], value);
            key.translation[0] = value[0];
            key.translation[1] = -value[2];
            key.translation[2] = value[1];
        }
    }
    AlignRotations(sequence);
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
    for (const NodeChannels& group : GroupChannels(animation, library.ignoredChannels)) {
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
