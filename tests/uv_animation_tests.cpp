#include "uv_animation_tests.h"

#include "core/json.h"
#include "converter/formats/uv_anim_dictionary.h"
#include "model/uv_animation_stream.h"
#include "model/uv_animations.h"
#include "test_support.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace tests {
namespace {

template <typename T>
T Read(const std::vector<uint8_t>& stream, size_t offset) {
    T value{};
    Check(offset + sizeof(T) <= stream.size(), "UV stream field is in range");
    if (offset + sizeof(T) <= stream.size()) {
        std::memcpy(&value, stream.data() + offset, sizeof(T));
    }
    return value;
}

std::vector<uint8_t> Stream(const std::string& json) {
    core::JsonValue value;
    std::string error;
    Check(core::ParseJson(json.data(), json.size(), value, error), "UV JSON parses: " + error);
    return model::UvAnimationStream(value);
}

void TestInterpolatorAndHeader() {
    const std::string keys = R"(,"keys":[{"time":0,"uv":[0,1,1,0,0,0]},)"
                             R"({"time":2.5,"uv":[0,1,1,0,0.5,0]}]})";
    const auto legacy = Stream(R"({"name":"scroll")" + keys);
    const auto linear = Stream(R"({"name":"scroll","interpolation":"linear")" + keys);
    const auto parameter = Stream(R"({"name":"scroll","interpolation":"parameter")" + keys);
    Check(legacy == parameter, "missing UV type retains parameter stream bytes");
    Check(Read<uint32_t>(legacy, 0) == 0x100 && Read<uint32_t>(legacy, 4) == 0x1C1,
          "RW animation version and parameter interpolator");
    Check(Read<uint32_t>(linear, 4) == 0x1C0, "linear UV type reaches the native stream");
    Check(Read<int32_t>(legacy, 8) == 2 && legacy.size() == 88 + 2 * 32,
          "native UV header and key count");
    Check(Read<float>(legacy, 16) == 2.5f, "unset duration uses the last key time");
    Check(Read<char>(legacy, 24) == 's' && Read<char>(legacy, 55) == '\0',
          "native UV name occupies its 32-byte field");
    const auto explicitDuration = Stream(R"({"name":"scroll","duration":0)" + keys);
    Check(explicitDuration.empty(), "zero duration never reaches the native animation reader");
}

void TestKeyBytesAndChannelLinks() {
    const auto stream = Stream(R"({"name":"channels","keys":[)"
                              R"({"time":0,"uv":[-0,1,1,0,0,0]},)"
                              R"({"time":0,"uv":[0,2,3,0.25,0.5,0.75]},)"
                              R"({"time":1,"uv":[0,1,1,0,1,2]},)"
                              R"({"time":1,"uv":[0,2,3,0.25,4,5]}]})");
    Check(Read<float>(stream, 88 + 4) == 0.0f &&
              std::signbit(Read<float>(stream, 88 + 4)),
          "native UV serialization preserves signed zero");
    Check(Read<float>(stream, 88 + 32 + 4 + 5 * 4) == 0.75f,
          "six stored UV values retain their wire order");
    Check(Read<int32_t>(stream, 88 + 2 * 32 + 28) == 0 &&
              Read<int32_t>(stream, 88 + 3 * 32 + 28) == 1,
          "opening zero-time keys set the predecessor stride");
    Check(Read<float>(stream, 88 + 3 * 32) == 1.0f,
          "equal-time UV keys retain their serialized order");
    // RtAnimAnimationGetNumNodes (0x7CD4F0): keys before the first that
    // follows key 0.
    int32_t nodes = 0;
    while (nodes < 4 && Read<int32_t>(stream, 88 + nodes * 32 + 28) != 0) {
        ++nodes;
    }
    Check(nodes == 2, "engine node count equals the opening zero-time keys");
    const auto single = Stream(R"({"name":"one","keys":[{"time":0,"uv":[0,1,1,0,0,0]},)"
                              R"({"time":1,"uv":[0,1,1,0,0,1]}]})");
    Check(Read<int32_t>(single, 88 + 28) == -1 && Read<int32_t>(single, 88 + 32 + 28) == 0,
          "an opening key never names key 0 as its predecessor");
    Check(Stream(R"({"name":"placeholder"})").empty(),
          "name-only UV entry has no key stream");
}

void TestSlotOwnership() {
    const std::string json = R"({"gtasa":{"uvAnimations":[)"
                             R"({"name":"","slot":0},)"
                             R"({"name":"second","slot":0,"keys":[{"time":0,"uv":[0,1,1,0,0,0]}]},)"
                             R"({"name":"placeholder","slot":3},)"
                             R"({"name":"linear","slot":7,"interpolation":"linear","keys":[)"
                             R"({"time":0,"uv":[1,0,0,1,0,0]},)"
                             R"({"time":1,"uv":[1,0,0,1,0,0]}]})"
                             R"(]}})";
    cgltf_material material{};
    material.extras.data = const_cast<char*>(json.c_str());
    const auto slots = model::UvAnimationStreams(&material);
    Check(slots.size() == 8, "sparse UV slots keep their original positions");
    Check(slots[0].stream.empty() && slots[0].placeholder.empty(),
          "empty-name first entry still owns its slot; later keys are dropped");
    Check(slots[3].placeholder == "placeholder", "name-only UV slot retains its name");
    Check(Read<uint32_t>(slots[7].stream, 4) == 0x1C0,
          "slot plan retains the linear interpolator");
    Check(model::UvAnimationStreams(nullptr).empty(), "absent UV material has no slots");
}

void TestUnsafeKeys() {
    const std::string key = R"({"time":0,"uv":[0,1,1,0,0,0]})";
    Check(Stream(R"({"name":"one","keys":[)" + key + "]}").empty(),
          "one key cannot make native GetNumNodes read past the stream");
    Check(Stream(R"({"duration":1e-40,"keys":[)" + key +
                     R"(,{"time":1,"uv":[0,1,1,0,0,0]}]})").empty(),
          "representable tiny durations cannot stall native repeated subtraction");
    Check(Stream(R"({"keys":[)" + key + "," + key + "]}").empty(),
          "all-zero opening keys have no second node keys");
    const std::string tail = R"(,"uv":[0,1,1,0,0,0]})";
    for (const char* times : {"2,1"}) {
        const std::string values(times);
        const auto a = values.substr(0, values.find(','));
        const auto b = values.substr(values.find(',') + 1);
        Check(Stream(R"({"keys":[)" + key + R"(,{"time":)" + a + tail +
                         R"(,{"time":)" + b + tail + "]}").empty(),
              "unordered key times are rejected");
    }
    Check(Stream(R"({"duration":1e-50,"keys":[)" + key +
                     R"(,{"time":1,"uv":[0,1,1,0,0,0]}]})").empty(),
          "positive JSON duration that becomes zero in float32 is rejected");
    Check(Stream(R"({"keys":[)" + key + "," + key +
                     R"(,{"time":1,"uv":[0,1,1,0,0,0]}]})").empty(),
          "every opening node needs a second key");
}

void TestOriginalPredecessors() {
    const auto stream = Stream(R"({"name":"source","keys":[)"
                               R"({"time":0,"uv":[0,1,1,0,0,0]},)"
                               R"({"time":1,"uv":[0,1,1,0,0,0]},)"
                               R"({"time":2,"uv":[0,1,1,0,0,0]}]})");
    auto chunk = [](uint32_t type, const std::vector<uint8_t>& data) {
        const uint32_t header[] = {type, static_cast<uint32_t>(data.size()), 0};
        const auto* bytes = reinterpret_cast<const uint8_t*>(header);
        std::vector<uint8_t> out(bytes, bytes + sizeof(header));
        out.insert(out.end(), data.begin(), data.end());
        return out;
    };
    for (const bool supported : {true, false}) {
        auto frames = stream;
        if (!supported) {
            const int32_t previous = 0;
            std::memcpy(frames.data() + 88 + 2 * 32 + 28, &previous, sizeof(previous));
        }
        auto dictionary = chunk(1, {1, 0, 0, 0});
        const auto animation = chunk(0x1B, frames);
        dictionary.insert(dictionary.end(), animation.begin(), animation.end());
        std::vector<formats::UvAnimation> parsed;
        const auto status = formats::ParseUvAnimDictionary(
            {dictionary.data(), dictionary.size()}, parsed);
        Check(status.Ok() == supported,
              "original UV chains cannot silently change during conversion: " + status.message);
    }
}

}  // namespace

void RunUvAnimationTests() {
    std::printf("UV animation streams\n");
    TestInterpolatorAndHeader();
    TestKeyBytesAndChannelLinks();
    TestSlotOwnership();
    TestUnsafeKeys();
    TestOriginalPredecessors();
}

}  // namespace tests
