#include "vehicle/vehicle_effects.h"

#include "core/json.h"
#include "core/log.h"
#include "model/colour_space.h"

#include <cmath>
#include <cstring>
#include <string>

namespace vehicle {
namespace {

constexpr uint32_t kTypeLight = 0;
constexpr float kDirectionScale = 100.0f;
// Light flag bits 1-2 hold the fog type; the others are named flags.
constexpr int kFogTypeShift = 1;
constexpr uint16_t kFogTypeMask = 0x0006;

// t2dEffectLightStreamData, as the 2dfx plugin reader expects it.
struct LightStream {
    uint8_t colour[4];
    float coronaFarClip;
    float pointLightRange;
    float coronaSize;
    float shadowSize;
    uint8_t flashType;
    uint8_t reflection;
    uint8_t flareType;
    uint8_t shadowMultiplier;
    uint8_t flagsLow;
    char coronaTexture[24];
    char shadowTexture[24];
    uint8_t shadowZDistance;
    uint8_t flagsHigh;
    int8_t direction[3];
};
static_assert(sizeof(LightStream) == 80);

struct NamedBit {
    uint16_t bit;
    const char* name;
};

constexpr NamedBit kLightFlags[] = {
    {0x0001, "checkObstacles"}, {0x0008, "noCorona"},  {0x0010, "onlyLongDistance"},
    {0x0020, "atDay"},          {0x0040, "atNight"},   {0x0080, "blink1"},
    {0x0100, "onlyFromBelow"},  {0x0200, "blink2"},    {0x0400, "updateHeightAboveGround"},
    {0x0800, "checkDirection"}, {0x1000, "blink3"},
};

constexpr const char* kFlashNames[] = {
    "constant", "random",   "randomWhenWet", "anim4x",  "anim2x",  "anim1x",  "unknown6",
    "trafficLight", "trainCrossing", "bridge", "onlyRain", "on5Off5", "on6Off4", "on4Off6",
};

constexpr const char* kFlareNames[] = {"none", "sun", "headlights"};

template <size_t Count>
uint8_t IndexOf(const char* const (&names)[Count], const std::string& value) {
    for (size_t i = 0; i < Count; ++i) {
        if (value == names[i]) {
            return static_cast<uint8_t>(i);
        }
    }
    return 0;
}

uint16_t Flags(const core::JsonValue& corona) {
    const int fogType = static_cast<int>(corona.NumberOr("fogType", 0.0));
    uint16_t flags = static_cast<uint16_t>((fogType << kFogTypeShift) & kFogTypeMask);
    const core::JsonValue* names = corona.Find("flags");
    for (size_t i = 0; names && i < names->Items().size(); ++i) {
        const std::string name = names->Items()[i].AsString("");
        for (const NamedBit& flag : kLightFlags) {
            flags = static_cast<uint16_t>(flags | (name == flag.name ? flag.bit : 0));
        }
    }
    return flags;
}

void CopyName(char (&target)[24], const std::string& name) {
    std::strncpy(target, name.c_str(), sizeof(target) - 1);
}

bool ReadLight(const DataNode& data, LightStream& light) {
    core::JsonValue storage;
    std::string error;
    const char* json = data.node->extras.data;
    if (!json || !core::ParseJson(json, std::strlen(json), storage, error)) {
        return false;
    }
    const core::JsonValue* gtasa = storage.Find("gtasa");
    const core::JsonValue* corona = gtasa ? gtasa->Find("corona") : nullptr;
    if (!corona) {
        return false;
    }
    light = {};
    for (int c = 0; c < 3; ++c) {
        light.colour[c] = model::ToSrgb8(data.node->light->color[c]);
    }
    light.colour[3] = static_cast<uint8_t>(corona->NumberOr("alpha", 255.0));
    light.coronaFarClip = static_cast<float>(corona->NumberOr("coronaFarClip", 0.0));
    light.pointLightRange = static_cast<float>(corona->NumberOr("pointLightRange", 0.0));
    light.coronaSize = static_cast<float>(corona->NumberOr("coronaSize", 0.0));
    light.shadowSize = static_cast<float>(corona->NumberOr("shadowSize", 0.0));
    light.flashType = IndexOf(kFlashNames, corona->StringOr("flash", "constant"));
    light.reflection = corona->BoolOr("reflection", false) ? 1 : 0;
    light.flareType = IndexOf(kFlareNames, corona->StringOr("flare", "none"));
    light.shadowMultiplier = static_cast<uint8_t>(corona->NumberOr("shadowIntensity", 0.0));
    light.shadowZDistance = static_cast<uint8_t>(corona->NumberOr("shadowZDistance", 0.0));
    const uint16_t flags = Flags(*corona);
    light.flagsLow = static_cast<uint8_t>(flags & 0xFF);
    light.flagsHigh = static_cast<uint8_t>(flags >> 8);
    CopyName(light.coronaTexture, corona->StringOr("coronaTexture", ""));
    CopyName(light.shadowTexture, corona->StringOr("shadowTexture", ""));
    const core::JsonValue* direction = corona->Find("direction");
    const bool hasDirection = direction && direction->Items().size() == 3;
    for (size_t c = 0; c < 3; ++c) {
        const double value = hasDirection ? direction->Items()[c].AsNumber(0.0) : (c == 2);
        light.direction[c] = static_cast<int8_t>(std::lround(value * kDirectionScale));
    }
    return true;
}

template <typename T>
void Append(std::vector<uint8_t>& out, const T& value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

}  // namespace

std::vector<uint8_t> BuildEffectStream(const VehicleTree& tree) {
    std::vector<uint8_t> entries;
    uint32_t count = 0;
    for (const DataNode& data : tree.lights) {
        LightStream light;
        if (!ReadLight(data, light)) {
            core::Log("node %s: corona without its fields, skipped",
                      data.node->name ? data.node->name : "");
            continue;
        }
        const float position[3] = {data.world.m[12], data.world.m[13], data.world.m[14]};
        Append(entries, position);
        Append(entries, kTypeLight);
        Append(entries, static_cast<uint32_t>(sizeof(LightStream)));
        Append(entries, light);
        ++count;
    }
    if (count == 0) {
        return {};
    }
    std::vector<uint8_t> stream;
    Append(stream, count);
    stream.insert(stream.end(), entries.begin(), entries.end());
    return stream;
}

}  // namespace vehicle
