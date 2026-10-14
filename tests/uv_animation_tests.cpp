#include "uv_animation_tests.h"

#include "core/json.h"
#include "model/uv_animation_stream.h"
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
    Check(Read<float>(explicitDuration, 16) == 0.0f, "explicit zero duration stays explicit");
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
    Check(Stream(R"({"name":"placeholder"})").empty(),
          "name-only UV entry has no key stream");
}

}  // namespace

void RunUvAnimationTests() {
    std::printf("UV animation streams\n");
    TestInterpolatorAndHeader();
    TestKeyBytesAndChannelLinks();
}

}  // namespace tests
