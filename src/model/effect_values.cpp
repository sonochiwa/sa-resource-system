#include "model/effect_values.h"

#include "model/colour_space.h"

#include "cgltf.h"

#include <cmath>
#include <cstring>
#include <iterator>
#include <string>

namespace model {
namespace {

constexpr float kDirectionScale = 100.0f;
// The 76-byte light form ends after the second flag byte and one pad byte.
constexpr size_t kLightSizeWithoutDirection = 76;

#pragma pack(push, 1)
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
    uint8_t pad[2];
};
#pragma pack(pop)
static_assert(sizeof(LightStream) == 80);

template <size_t Size>
void CopyName(char (&target)[Size], const std::string& name) {
    std::strncpy(target, name.c_str(), Size - 1);
}

}  // namespace

const char* const kFlashNames[14] = {
    "constant",     "random",        "randomWhenWet", "anim4x",   "anim2x",
    "anim1x",       "unknown6",      "trafficLight",  "trainCrossing", "bridge",
    "onlyRain",     "on5Off5",       "on6Off4",       "on4Off6",
};
const char* const kFlareNames[3] = {"none", "sun", "headlights"};
const EffectBit kLightFlagBits[11] = {
    {0x0001, "checkObstacles"}, {0x0008, "noCorona"},  {0x0010, "onlyLongDistance"},
    {0x0020, "atDay"},          {0x0040, "atNight"},   {0x0080, "blink1"},
    {0x0100, "onlyFromBelow"},  {0x0200, "blink2"},    {0x0400, "updateHeightAboveGround"},
    {0x0800, "checkDirection"}, {0x1000, "blink3"},
};
const char* const kAttractorNames[10] = {"atm",     "seat",          "stop",   "pizza",
                                         "shelter", "triggerScript", "lookAt", "scripted",
                                         "park",    "step"};
const char* const kInteriorNames[9] = {"shop",     "office",  "lounge",     "bedroom",  "kitchen",
                                       "bathroom", "offLicence", "hotelRoom", "misc"};
const char* const kCoverUsageNames[3] = {"lowCover", "wallToLeft", "wallToRight"};
const char* const kEscalatorDirectionNames[2] = {"down", "up"};
const char* const kPaletteNames[4] = {"white", "black", "grey", "red"};
const EffectBit kEntryExitFlagBits[16] = {
    {0x0001, "unknownInterior"},     {0x0002, "unknownPairing"},
    {0x0004, "createLinkedPair"},    {0x0008, "rewardInterior"},
    {0x0010, "usedRewardEntrance"},  {0x0020, "carsAndAircraft"},
    {0x0040, "bikesAndMotorcycles"}, {0x0080, "disableOnFoot"},
    {0x0100, "acceptNpcGroup"},      {0x0200, "foodDateFlag"},
    {0x0400, "timedEffect"},         {0x0800, "disableExit"},
    {0x1000, "burglaryAccess"},      {0x2000, "enteredWithoutExit"},
    {0x4000, "enableAccess"},        {0x8000, "deleteEnex"},
};

int EnumValue(const core::JsonValue* value, const char* const* names, size_t count,
              int fallback) {
    if (!value) {
        return fallback;
    }
    if (value->IsNumber()) {
        return static_cast<int>(value->AsNumber(fallback));
    }
    const std::string name = value->AsString("");
    for (size_t i = 0; i < count; ++i) {
        if (name == names[i]) {
            return static_cast<int>(i);
        }
    }
    return fallback;
}

uint16_t NamedBits(const core::JsonValue* names, const EffectBit* bits, size_t count) {
    uint16_t result = 0;
    for (size_t i = 0; names && i < names->Items().size(); ++i) {
        const std::string name = names->Items()[i].AsString("");
        for (size_t b = 0; b < count; ++b) {
            result = static_cast<uint16_t>(result | (name == bits[b].name ? bits[b].bit : 0));
        }
    }
    return result;
}

std::vector<uint8_t> LightPayload(const cgltf_node& node, const core::JsonValue& corona) {
    LightStream light = {};
    for (int c = 0; c < 3; ++c) {
        light.colour[c] = node.light ? ToSrgb8(node.light->color[c]) : 0;
    }
    light.colour[3] = static_cast<uint8_t>(corona.NumberOr("alpha", 255.0));
    light.coronaFarClip = static_cast<float>(corona.NumberOr("coronaFarClip", 0.0));
    light.pointLightRange = static_cast<float>(corona.NumberOr("pointLightRange", 0.0));
    light.coronaSize = static_cast<float>(corona.NumberOr("coronaSize", 0.0));
    light.shadowSize = static_cast<float>(corona.NumberOr("shadowSize", 0.0));
    light.flashType = static_cast<uint8_t>(
        EnumValue(corona.Find("flash"), kFlashNames, std::size(kFlashNames), 0));
    light.reflection = corona.BoolOr("reflection", false) ? 1 : 0;
    light.flareType = static_cast<uint8_t>(
        EnumValue(corona.Find("flare"), kFlareNames, std::size(kFlareNames), 0));
    light.shadowMultiplier = static_cast<uint8_t>(corona.NumberOr("shadowIntensity", 0.0));
    light.shadowZDistance = static_cast<uint8_t>(corona.NumberOr("shadowZDistance", 0.0));
    const int fogType = static_cast<int>(corona.NumberOr("fogType", 0.0));
    const uint16_t flags = static_cast<uint16_t>(
        ((fogType << kFogTypeShift) & kFogTypeMask) |
        NamedBits(corona.Find("flags"), kLightFlagBits, std::size(kLightFlagBits)) |
        (static_cast<uint16_t>(corona.NumberOr("legacyFlags", 0.0)) & kUnnamedLightFlags));
    light.flagsLow = static_cast<uint8_t>(flags & 0xFF);
    light.flagsHigh = static_cast<uint8_t>(flags >> 8);
    CopyName(light.coronaTexture, corona.StringOr("coronaTexture", ""));
    CopyName(light.shadowTexture, corona.StringOr("shadowTexture", ""));
    const core::JsonValue* direction = corona.Find("direction");
    const bool hasDirection = direction && direction->Items().size() == 3;
    for (size_t c = 0; hasDirection && c < 3; ++c) {
        light.direction[c] =
            static_cast<int8_t>(std::lround(direction->Items()[c].AsNumber(0.0) * kDirectionScale));
    }
    const auto* bytes = reinterpret_cast<const uint8_t*>(&light);
    const size_t size = hasDirection ? sizeof(light) : kLightSizeWithoutDirection;
    return std::vector<uint8_t>(bytes, bytes + size);
}

}  // namespace model
