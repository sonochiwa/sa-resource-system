#include "model/uv_animation_stream.h"

#include "core/json.h"

#include <cstring>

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

template <typename T>
void Append(std::vector<uint8_t>& out, const T& value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

}  // namespace

std::vector<uint8_t> UvAnimationStream(const core::JsonValue& animation) {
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

}  // namespace model
