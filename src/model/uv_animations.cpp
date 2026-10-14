#include "model/uv_animations.h"

#include "core/json.h"
#include "core/log.h"
#include "game/object_api.h"
#include "game/plugin_types.h"
#include "game/rw_api.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace model {
namespace {

// RtAnimAnimation stream: version, interpolator type (rpUVANIMPARAMKEYFRAME),
// then the UV animation custom data and key frames.
constexpr uint32_t kAnimationVersion = 0x100;
constexpr uint32_t kParamKeyFrames = 0x1C1;
constexpr uint32_t kLinearKeyFrames = 0x1C0;
constexpr size_t kNameSize = 32;
constexpr size_t kChannelMapSize = 8;
constexpr size_t kKeyValues = 6;

template <typename T>
void Append(std::vector<uint8_t>& out, const T& value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

std::vector<uint8_t> AnimationStream(const core::JsonValue& animation) {
    const core::JsonValue* keys = animation.Find("keys");
    const size_t count = keys ? keys->Items().size() : 0;
    if (count == 0) {
        return {};
    }
    size_t nodes = 0;
    while (nodes < count && keys->Items()[nodes].NumberOr("time", 0.0) == 0.0) {
        ++nodes;
    }
    nodes = nodes == 0 ? 1 : nodes;
    const double last = keys->Items()[count - 1].NumberOr("time", 0.0);
    std::vector<uint8_t> out;
    Append(out, kAnimationVersion);
    Append(out, animation.StringOr("interpolation", "parameter") == "linear"
                    ? kLinearKeyFrames
                    : kParamKeyFrames);
    Append(out, static_cast<int32_t>(count));
    Append(out, int32_t{0});
    Append(out, static_cast<float>(animation.NumberOr("duration", last)));
    Append(out, int32_t{0});
    char name[kNameSize] = {};
    std::strncpy(name, animation.StringOr("name", "").c_str(), kNameSize - 1);
    Append(out, name);
    const uint32_t channels[kChannelMapSize] = {};
    Append(out, channels);
    for (size_t i = 0; i < count; ++i) {
        const core::JsonValue& key = keys->Items()[i];
        Append(out, static_cast<float>(key.NumberOr("time", 0.0)));
        const core::JsonValue* uv = key.Find("uv");
        for (size_t v = 0; v < kKeyValues; ++v) {
            const bool present = uv && v < uv->Items().size();
            Append(out, static_cast<float>(present ? uv->Items()[v].AsNumber(0.0) : 0.0));
        }
        Append(out, static_cast<int32_t>(i >= nodes ? i - nodes : 0));
    }
    return out;
}

}  // namespace

UvAnimationSlots UvAnimationStreams(const cgltf_material* material) {
    const char* json = material ? material->extras.data : nullptr;
    core::JsonValue root;
    std::string error;
    if (!json || !core::ParseJson(json, std::strlen(json), root, error)) {
        return {};
    }
    const core::JsonValue* gtasa = root.Find("gtasa");
    const core::JsonValue* animations = gtasa ? gtasa->Find("uvAnimations") : nullptr;
    UvAnimationSlots slots;
    for (size_t i = 0; animations && i < animations->Items().size(); ++i) {
        const core::JsonValue& animation = animations->Items()[i];
        const size_t slot = static_cast<size_t>(animation.NumberOr("slot", static_cast<double>(i)));
        if (slot >= kUvAnimationSlots) {
            core::Log("UV animation %s: slot %u is past the eight the plugin has",
                      animation.StringOr("name", "").c_str(), static_cast<unsigned>(slot));
            continue;
        }
        slots.resize(std::max(slots.size(), slot + 1));
        // The UV Animation PLG holds one animation per slot.
        UvAnimationSlot& target = slots[slot];
        if (!target.stream.empty() || !target.placeholder.empty()) {
            core::Log("UV animation %s: slot %u already plays another animation; dropped",
                      animation.StringOr("name", "").c_str(), static_cast<unsigned>(slot));
            continue;
        }
        if (animation.Find("keys")) {
            target.stream = AnimationStream(animation);
        } else {
            target.placeholder = animation.StringOr("name", "");
        }
    }
    return slots;
}

bool AttachUvAnimations(const UvAnimationSlots& slots, game::RpMaterial* target) {
    bool attached = false;
    for (size_t slot = 0; slot < slots.size() && slot < kUvAnimationSlots; ++slot) {
        const UvAnimationSlot& entry = slots[slot];
        if (entry.stream.empty() && entry.placeholder.empty()) {
            continue;
        }
        void* animation =
            entry.stream.empty()
                ? game::CreateUvAnimationPlaceholder(entry.placeholder.c_str())
                : game::ReadUvAnimation(entry.stream.data(),
                                        static_cast<uint32_t>(entry.stream.size()));
        if (!animation) {
            core::Log("UV animation %u of a material cannot be read",
                      static_cast<unsigned>(slot));
            continue;
        }
        game::SetMaterialUvAnimation(target, animation, static_cast<uint32_t>(slot));
        game::ReleaseUvAnimation(animation);
        attached = true;
    }
    // The dual texture effect with the UV transform was set up with the
    // material (model/material_builder.cpp).
    if (attached && game::RpMatFXMaterialGetEffects(target) != game::kMatFxDualUvTransform) {
        game::RpMatFXMaterialSetEffects(target, game::kMatFxUvTransform);
    }
    return attached;
}

}  // namespace model
