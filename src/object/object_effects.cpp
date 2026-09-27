#include "object/object_effects.h"

#include "core/json.h"
#include "core/log.h"
#include "model/colour_space.h"

#include <cmath>
#include <cstring>
#include <string>

namespace object {
namespace {

enum EffectType : uint32_t {
    kLight = 0,
    kParticle = 1,
    kAttractor = 3,
    kSunGlare = 4,
    kInterior = 5,
    kEntryExit = 6,
    kRoadsign = 7,
    kTriggerPoint = 8,
    kCover = 9,
    kEscalator = 10,
};

constexpr float kDirectionScale = 100.0f;
constexpr int kFogTypeShift = 1;
constexpr uint16_t kFogTypeMask = 0x0006;
constexpr int kInteriorTest = 99;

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

constexpr NamedBit kEntryExitFlags[] = {
    {0x0001, "unknownInterior"},   {0x0002, "unknownPairing"},      {0x0004, "createLinkedPair"},
    {0x0008, "rewardInterior"},    {0x0010, "usedRewardEntrance"}, {0x0020, "carsAndAircraft"},
    {0x0040, "bikesAndMotorcycles"}, {0x0080, "disableOnFoot"},    {0x0100, "acceptNpcGroup"},
    {0x0200, "foodDateFlag"},      {0x0400, "timedEffect"},         {0x0800, "disableExit"},
    {0x1000, "burglaryAccess"},    {0x2000, "enteredWithoutExit"},  {0x4000, "enableAccess"},
    {0x8000, "deleteEnex"},
};

constexpr const char* kFlashNames[] = {
    "constant", "random",   "randomWhenWet", "anim4x",  "anim2x",  "anim1x",  "unknown6",
    "trafficLight", "trainCrossing", "bridge", "onlyRain", "on5Off5", "on6Off4", "on4Off6",
};
constexpr const char* kFlareNames[] = {"none", "sun", "headlights"};
constexpr const char* kAttractorNames[] = {"atm",     "seat",          "stop",   "pizza",
                                           "shelter", "triggerScript", "lookAt", "scripted",
                                           "park",    "step"};
constexpr const char* kInteriorNames[] = {"shop",       "office",   "lounge",
                                          "bedroom",    "kitchen",  "bathroom",
                                          "offLicence", "hotelRoom", "misc"};
constexpr const char* kCoverUsages[] = {"lowCover", "wallToLeft", "wallToRight"};
constexpr const char* kPaletteNames[] = {"white", "black", "grey", "red"};
constexpr int kCharsPerLine[] = {16, 2, 4, 8};

// Payloads of the 2dfx plugin stream (t2dEffect*StreamData).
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
struct AttractorStream {
    int32_t type;
    float queue[3];
    float use[3];
    float forward[3];
    char script[8];
    int32_t probability;
    uint8_t unknown1;
    uint8_t pad1;
    uint8_t flags;
    uint8_t pad2;
};
struct InteriorStream {
    uint8_t type;
    int8_t group;
    uint8_t width;
    uint8_t depth;
    uint8_t height;
    int8_t door;
    int8_t doorLimits[6];
    int8_t windowLimits[6];
    int8_t noGo[12];
    uint8_t seed;
    uint8_t status;
    float rotation;
};
struct EntryExitStream {
    float enterAngle;
    float radius[2];
    float exit[3];
    float exitAngle;
    int16_t interior;
    uint8_t flagsLow;
    uint8_t skyColour;
    char name[8];
    uint8_t timeOn;
    uint8_t timeOff;
    uint8_t flagsHigh;
    uint8_t pad;
};
struct RoadsignStream {
    float size[2];
    float rotation[3];
    uint16_t flags;
    char text[4][16];
    uint8_t pad[2];
};
struct CoverStream {
    float direction[2];
    uint8_t usage;
    uint8_t pad[3];
};
struct EscalatorStream {
    float bottom[3];
    float top[3];
    float end[3];
    uint8_t direction;
    uint8_t pad[3];
};
#pragma pack(pop)
static_assert(sizeof(LightStream) == 80);
static_assert(sizeof(AttractorStream) == 56);
static_assert(sizeof(InteriorStream) == 36);
static_assert(sizeof(EntryExitStream) == 44);
static_assert(sizeof(RoadsignStream) == 88);
static_assert(sizeof(CoverStream) == 12);
static_assert(sizeof(EscalatorStream) == 40);

template <size_t Count>
int IndexOf(const char* const (&names)[Count], const std::string& value, int fallback) {
    for (size_t i = 0; i < Count; ++i) {
        if (value == names[i]) {
            return static_cast<int>(i);
        }
    }
    return fallback;
}

template <size_t Count>
uint16_t Bits(const NamedBit (&bits)[Count], const core::JsonValue* names) {
    uint16_t result = 0;
    for (size_t i = 0; names && i < names->Items().size(); ++i) {
        const std::string name = names->Items()[i].AsString("");
        for (const NamedBit& bit : bits) {
            result = static_cast<uint16_t>(result | (name == bit.name ? bit.bit : 0));
        }
    }
    return result;
}

template <size_t Size>
void CopyName(char (&target)[Size], const std::string& name) {
    std::strncpy(target, name.c_str(), Size);
}

void ReadFloats(const core::JsonValue& object, const char* key, float* out, size_t count) {
    const core::JsonValue* array = object.Find(key);
    for (size_t i = 0; array && i < count && i < array->Items().size(); ++i) {
        out[i] = static_cast<float>(array->Items()[i].AsNumber(0.0));
    }
}

void ReadSigned(const core::JsonValue& object, const char* key, int8_t* out, size_t count) {
    const core::JsonValue* array = object.Find(key);
    for (size_t i = 0; i < count; ++i) {
        const bool present = array && i < array->Items().size();
        out[i] = static_cast<int8_t>(present ? array->Items()[i].AsNumber(-1.0) : -1.0);
    }
}

// An offset from the effect position, added in double precision so that the
// stored model-space point comes back exactly.
void ReadPoint(const core::JsonValue& object, const char* key, const float* position,
               float* out) {
    const core::JsonValue* array = object.Find(key);
    for (size_t i = 0; i < 3; ++i) {
        const double offset = array && i < array->Items().size() ? array->Items()[i].AsNumber(0.0)
                                                                 : 0.0;
        out[i] = static_cast<float>(position[i] + offset);
    }
}

template <typename T>
void Append(std::vector<uint8_t>& out, const T& value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

LightStream Light(const cgltf_node& node, const core::JsonValue& corona) {
    LightStream light = {};
    for (int c = 0; c < 3; ++c) {
        light.colour[c] = node.light ? model::ToSrgb8(node.light->color[c]) : 0;
    }
    light.colour[3] = static_cast<uint8_t>(corona.NumberOr("alpha", 255.0));
    light.coronaFarClip = static_cast<float>(corona.NumberOr("coronaFarClip", 0.0));
    light.pointLightRange = static_cast<float>(corona.NumberOr("pointLightRange", 0.0));
    light.coronaSize = static_cast<float>(corona.NumberOr("coronaSize", 0.0));
    light.shadowSize = static_cast<float>(corona.NumberOr("shadowSize", 0.0));
    light.flashType =
        static_cast<uint8_t>(IndexOf(kFlashNames, corona.StringOr("flash", "constant"), 0));
    light.reflection = corona.BoolOr("reflection", false) ? 1 : 0;
    light.flareType =
        static_cast<uint8_t>(IndexOf(kFlareNames, corona.StringOr("flare", "none"), 0));
    light.shadowMultiplier = static_cast<uint8_t>(corona.NumberOr("shadowIntensity", 0.0));
    light.shadowZDistance = static_cast<uint8_t>(corona.NumberOr("shadowZDistance", 0.0));
    const int fogType = static_cast<int>(corona.NumberOr("fogType", 0.0));
    const uint16_t flags = static_cast<uint16_t>(((fogType << kFogTypeShift) & kFogTypeMask) |
                                                 Bits(kLightFlags, corona.Find("flags")));
    light.flagsLow = static_cast<uint8_t>(flags & 0xFF);
    light.flagsHigh = static_cast<uint8_t>(flags >> 8);
    CopyName(light.coronaTexture, corona.StringOr("coronaTexture", ""));
    CopyName(light.shadowTexture, corona.StringOr("shadowTexture", ""));
    const core::JsonValue* direction = corona.Find("direction");
    const bool hasDirection = direction && direction->Items().size() == 3;
    for (size_t c = 0; c < 3; ++c) {
        const double value = hasDirection ? direction->Items()[c].AsNumber(0.0) : (c == 2);
        light.direction[c] = static_cast<int8_t>(std::lround(value * kDirectionScale));
    }
    return light;
}

// Appends the payload of an effect node; false for an unknown type.
bool AppendEffect(const core::JsonValue& effect, const float* position, uint32_t& type,
                  std::vector<uint8_t>& payload) {
    const std::string name = effect.StringOr("type", "");
    if (name == "particle") {
        type = kParticle;
        char fx[24] = {};
        CopyName(fx, effect.StringOr("fx", ""));
        Append(payload, fx);
    } else if (name == "attractor") {
        type = kAttractor;
        AttractorStream a = {};
        a.type = IndexOf(kAttractorNames, effect.StringOr("attractor", ""), 0);
        ReadFloats(effect, "queueDir", a.queue, 3);
        ReadFloats(effect, "useDir", a.use, 3);
        ReadFloats(effect, "forwardDir", a.forward, 3);
        CopyName(a.script, effect.StringOr("script", ""));
        a.probability = static_cast<int32_t>(effect.NumberOr("probability", 0.0));
        a.unknown1 = static_cast<uint8_t>(effect.NumberOr("unknown1", 0.0));
        a.flags = static_cast<uint8_t>(effect.NumberOr("flags", 0.0));
        Append(payload, a);
    } else if (name == "sunGlare") {
        type = kSunGlare;
    } else if (name == "interior") {
        type = kInterior;
        InteriorStream s = {};
        const std::string kind = effect.StringOr("interior", "");
        s.type = static_cast<uint8_t>(kind == "test" ? kInteriorTest
                                                     : IndexOf(kInteriorNames, kind, 0));
        s.group = static_cast<int8_t>(effect.NumberOr("group", 0.0));
        s.width = static_cast<uint8_t>(effect.NumberOr("width", 0.0));
        s.depth = static_cast<uint8_t>(effect.NumberOr("depth", 0.0));
        s.height = static_cast<uint8_t>(effect.NumberOr("height", 0.0));
        s.door = static_cast<int8_t>(effect.NumberOr("door", -1.0));
        ReadSigned(effect, "leftDoor", &s.doorLimits[0], 2);
        ReadSigned(effect, "rightDoor", &s.doorLimits[2], 2);
        ReadSigned(effect, "topDoor", &s.doorLimits[4], 2);
        ReadSigned(effect, "leftWindow", &s.windowLimits[0], 2);
        ReadSigned(effect, "rightWindow", &s.windowLimits[2], 2);
        ReadSigned(effect, "topWindow", &s.windowLimits[4], 2);
        ReadSigned(effect, "noGoLeft", &s.noGo[0], 3);
        ReadSigned(effect, "noGoBottom", &s.noGo[3], 3);
        ReadSigned(effect, "noGoWidth", &s.noGo[6], 3);
        ReadSigned(effect, "noGoDepth", &s.noGo[9], 3);
        s.seed = static_cast<uint8_t>(effect.NumberOr("seed", 0.0));
        s.status = static_cast<uint8_t>(effect.NumberOr("status", 0.0));
        s.rotation = static_cast<float>(effect.NumberOr("rotation", 0.0));
        Append(payload, s);
    } else if (name == "enex") {
        type = kEntryExit;
        EntryExitStream e = {};
        e.enterAngle = static_cast<float>(effect.NumberOr("enterAngle", 0.0));
        ReadFloats(effect, "radius", e.radius, 2);
        ReadFloats(effect, "exitPosition", e.exit, 3);
        e.exitAngle = static_cast<float>(effect.NumberOr("exitAngle", 0.0));
        e.interior = static_cast<int16_t>(effect.NumberOr("interior", 0.0));
        const uint16_t flags = Bits(kEntryExitFlags, effect.Find("flags"));
        e.flagsLow = static_cast<uint8_t>(flags & 0xFF);
        e.flagsHigh = static_cast<uint8_t>(flags >> 8);
        e.skyColour = static_cast<uint8_t>(effect.NumberOr("skyColor", 0.0));
        CopyName(e.name, effect.StringOr("name", ""));
        e.timeOn = static_cast<uint8_t>(effect.NumberOr("timeOn", 0.0));
        e.timeOff = static_cast<uint8_t>(effect.NumberOr("timeOff", 24.0));
        Append(payload, e);
    } else if (name == "roadsign") {
        type = kRoadsign;
        RoadsignStream r = {};
        ReadFloats(effect, "size", r.size, 2);
        ReadFloats(effect, "rotation", r.rotation, 3);
        const core::JsonValue* lines = effect.Find("lines");
        const size_t count = lines ? lines->Items().size() : 0;
        int chars = 0;
        for (int i = 0; i < 4; ++i) {
            chars = kCharsPerLine[i] == static_cast<int>(effect.NumberOr("charsPerLine", 16.0))
                        ? i
                        : chars;
        }
        const int palette = IndexOf(kPaletteNames, effect.StringOr("palette", "white"), 0);
        r.flags = static_cast<uint16_t>((count & 3) | chars << 2 | palette << 4);
        for (size_t i = 0; i < 4; ++i) {
            // Unused lines hold underscores in the vanilla files; the sign
            // shows only the flags' line count.
            if (i < count) {
                CopyName(r.text[i], lines->Items()[i].AsString(""));
            } else {
                std::memset(r.text[i], '_', sizeof(r.text[i]));
            }
        }
        Append(payload, r);
    } else if (name == "triggerPoint") {
        type = kTriggerPoint;
        Append(payload, static_cast<int32_t>(effect.NumberOr("id", 0.0)));
    } else if (name == "cover") {
        type = kCover;
        CoverStream c = {};
        ReadFloats(effect, "direction", c.direction, 2);
        c.usage = static_cast<uint8_t>(IndexOf(kCoverUsages, effect.StringOr("usage", ""), 0));
        Append(payload, c);
    } else if (name == "escalator") {
        type = kEscalator;
        EscalatorStream e = {};
        ReadPoint(effect, "bottom", position, e.bottom);
        ReadPoint(effect, "top", position, e.top);
        ReadPoint(effect, "end", position, e.end);
        e.direction = effect.StringOr("direction", "") == "up" ? 1 : 0;
        Append(payload, e);
    } else {
        return false;
    }
    return true;
}

}  // namespace

std::vector<uint8_t> BuildEffectStream(const std::vector<DataNode>& effects) {
    std::vector<uint8_t> entries;
    uint32_t count = 0;
    for (const DataNode& data : effects) {
        const cgltf_node& node = *data.node;
        core::JsonValue root;
        std::string error;
        const char* json = node.extras.data;
        const core::JsonValue* gtasa = nullptr;
        if (json && core::ParseJson(json, std::strlen(json), root, error)) {
            gtasa = root.Find("gtasa");
        }
        const float position[3] = {data.world.m[12], data.world.m[13], data.world.m[14]};
        std::vector<uint8_t> payload;
        uint32_t type = kLight;
        const core::JsonValue* corona = gtasa ? gtasa->Find("corona") : nullptr;
        const core::JsonValue* effect = gtasa ? gtasa->Find("effect") : nullptr;
        if (corona) {
            Append(payload, Light(node, *corona));
        } else if (!effect || !AppendEffect(*effect, position, type, payload)) {
            core::Log("node %s: effect without a known type, skipped", node.name ? node.name : "");
            continue;
        }
        Append(entries, position);
        Append(entries, type);
        Append(entries, static_cast<uint32_t>(payload.size()));
        entries.insert(entries.end(), payload.begin(), payload.end());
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

}  // namespace object
