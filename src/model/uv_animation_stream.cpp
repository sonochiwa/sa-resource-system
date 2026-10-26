#include "model/uv_animation_stream.h"
#include "model/uv_animations.h"
#include "core/log.h"

#include "core/json.h"

#include <algorithm>
#include <cstring>
#include <cmath>
#include <limits>
#include <string>

namespace model {
namespace {

// RtAnimAnimation stream: version, linear or parameter interpolator type,
// then the UV animation custom data and key frames.
constexpr uint32_t kAnimationVersion = 0x100;
constexpr uint32_t kParamKeyFrames = 0x1C1;
constexpr uint32_t kLinearKeyFrames = 0x1C0;
constexpr size_t kNameSize = 32;
constexpr size_t kChannelMapSize = 8;
constexpr size_t kKeyValues = 6;
// Bound the native repeated-subtraction wrap loop as well as excluding zero.
constexpr float kMinimumDuration = 0.001f;
// The reader turns every key's previous index into a pointer, and the node
// count is the number of keys before the first that points at key 0
// (RtAnimAnimationGetNumNodes, 0x7CD4F0). An opening key has no predecessor:
// pointing at key 0 would leave no nodes, and the interpolator's search for
// the next key (0x7CD9EF) would never end. Vanilla files hold leftovers there.
constexpr int32_t kNoPreviousKey = -1;

template <typename T>
void Append(std::vector<uint8_t>& out, const T& value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

}  // namespace

std::string UvAnimationError(const core::JsonValue& animation) {
    const auto* keys = animation.Find("keys");
    const auto* duration = animation.Find("duration");
    if (duration && (!duration->IsNumber() ||
                     !std::isfinite(static_cast<float>(duration->AsNumber(0.0))) ||
                     static_cast<float>(duration->AsNumber(0.0)) < kMinimumDuration)) {
        return "duration must remain finite and at least 0.001 seconds as a 32-bit float";
    }
    if (!keys) {
        return {};
    }
    if (!keys->IsArray() || keys->Items().size() < 2 ||
        keys->Items().size() > static_cast<size_t>(std::numeric_limits<int32_t>::max())) {
        return "inline keys need at least two frames";
    }
    std::vector<float> times;
    for (const auto& key : keys->Items()) {
        const auto* time = key.Find("time");
        const auto* uv = key.Find("uv");
        if (!time || !time->IsNumber() || !uv || !uv->IsArray() ||
            uv->Items().size() != kKeyValues) {
            return "each key needs a time and six UV values";
        }
        const float value = static_cast<float>(time->AsNumber(0.0));
        if (!std::isfinite(value) || value < 0.0f ||
            (!times.empty() && value < times.back())) {
            return "key times must be finite, nonnegative and in time order";
        }
        for (const auto& number : uv->Items()) {
            if (!number.IsNumber() ||
                !std::isfinite(static_cast<float>(number.AsNumber(0.0)))) {
                return "UV values must fit finite 32-bit floats";
            }
        }
        times.push_back(value);
    }
    size_t nodes = 0;
    while (nodes < times.size() && times[nodes] == 0.0f) {
        ++nodes;
    }
    if (nodes == 0 || nodes > kChannelMapSize || times.size() / nodes < 2) {
        return "start with one zero-time key per node (at most eight), then a second per node";
    }
    if (!duration && times.back() < kMinimumDuration) {
        return "the inferred duration must be at least 0.001 seconds";
    }
    return {};
}

std::vector<uint8_t> UvAnimationStream(const core::JsonValue& animation) {
    const std::string error = UvAnimationError(animation);
    if (!error.empty()) {
        core::Log("UV animation %s: %s; animation ignored",
                  animation.StringOr("name", "").c_str(), error.c_str());
        return {};
    }
    const core::JsonValue* keys = animation.Find("keys");
    const size_t count = keys ? keys->Items().size() : 0;
    if (count == 0) {
        return {};
    }
    size_t nodes = 0;
    while (nodes < count && static_cast<float>(keys->Items()[nodes].NumberOr("time", 0.0)) == 0.0f) {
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
        Append(out, i >= nodes ? static_cast<int32_t>(i - nodes) : kNoPreviousKey);
    }
    return out;
}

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
    std::vector<bool> occupied(kUvAnimationSlots, false);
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
        if (occupied[slot]) {
            core::Log("UV animation %s: slot %u already plays another animation; dropped",
                      animation.StringOr("name", "").c_str(), static_cast<unsigned>(slot));
            continue;
        }
        occupied[slot] = true;
        if (animation.Find("keys")) {
            target.stream = UvAnimationStream(animation);
        } else {
            target.placeholder = animation.StringOr("name", "");
        }
    }
    return slots;
}

}  // namespace model
