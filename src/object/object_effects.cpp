#include "object/object_effects.h"

#include "core/json.h"
#include "core/log.h"
#include "model/effect_values.h"

#include <cstring>
#include <iterator>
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

constexpr int kCharsPerLine[] = {16, 2, 4, 8};
constexpr size_t kRoadsignLines = 4;
// The vanilla text of a road sign line past the line count.
constexpr char kRoadsignFiller = '_';

// Payloads of the 2dfx plugin stream (t2dEffect*StreamData).
#pragma pack(push, 1)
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
static_assert(sizeof(AttractorStream) == 56);
static_assert(sizeof(InteriorStream) == 36);
static_assert(sizeof(EntryExitStream) == 44);
static_assert(sizeof(RoadsignStream) == 88);
static_assert(sizeof(CoverStream) == 12);
static_assert(sizeof(EscalatorStream) == 40);
// The 40-byte form ends before the times and the second flag byte; the 2dfx
// reader (0x6F9FD0) then opens the entrance from 0 to 24.
constexpr size_t kEntryExitSizeWithoutTimes = 40;

template <size_t Size>
void CopyName(char (&target)[Size], const std::string& name) {
    std::strncpy(target, name.c_str(), Size);
}

template <size_t Count>
int Value(const core::JsonValue& object, const char* key, const char* const (&names)[Count],
          int fallback) {
    return model::EnumValue(object.Find(key), names, Count, fallback);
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

void AppendAttractor(const core::JsonValue& effect, std::vector<uint8_t>& payload) {
    AttractorStream a = {};
    a.type = Value(effect, "attractor", model::kAttractorNames, 0);
    ReadFloats(effect, "queueDir", a.queue, 3);
    ReadFloats(effect, "useDir", a.use, 3);
    ReadFloats(effect, "forwardDir", a.forward, 3);
    CopyName(a.script, effect.StringOr("script", ""));
    a.probability = static_cast<int32_t>(effect.NumberOr("probability", 0.0));
    a.unknown1 = static_cast<uint8_t>(effect.NumberOr("unknown1", 0.0));
    a.flags = static_cast<uint8_t>(effect.NumberOr("flags", 0.0));
    Append(payload, a);
}

void AppendInterior(const core::JsonValue& effect, std::vector<uint8_t>& payload) {
    InteriorStream s = {};
    s.type = static_cast<uint8_t>(effect.StringOr("interior", "") == "test"
                                      ? model::kInteriorTest
                                      : Value(effect, "interior", model::kInteriorNames, 0));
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
}

// Without times the entry is the 40-byte form, which has no second flag
// byte either; flags that need it take the long form with the reader's
// default hours.
void AppendEntryExit(const core::JsonValue& effect, std::vector<uint8_t>& payload) {
    EntryExitStream e = {};
    e.enterAngle = static_cast<float>(effect.NumberOr("enterAngle", 0.0));
    ReadFloats(effect, "radius", e.radius, 2);
    ReadFloats(effect, "exitPosition", e.exit, 3);
    e.exitAngle = static_cast<float>(effect.NumberOr("exitAngle", 0.0));
    e.interior = static_cast<int16_t>(effect.NumberOr("interior", 0.0));
    const uint16_t flags = model::NamedBits(effect.Find("flags"), model::kEntryExitFlagBits,
                                            std::size(model::kEntryExitFlagBits));
    e.flagsLow = static_cast<uint8_t>(flags & 0xFF);
    e.flagsHigh = static_cast<uint8_t>(flags >> 8);
    e.skyColour = static_cast<uint8_t>(effect.NumberOr("skyColor", 0.0));
    CopyName(e.name, effect.StringOr("name", ""));
    e.timeOn = static_cast<uint8_t>(effect.NumberOr("timeOn", 0.0));
    e.timeOff = static_cast<uint8_t>(effect.NumberOr("timeOff", 24.0));
    const bool times = effect.Find("timeOn") || effect.Find("timeOff") || e.flagsHigh != 0;
    const auto* bytes = reinterpret_cast<const uint8_t*>(&e);
    payload.insert(payload.end(), bytes,
                   bytes + (times ? sizeof(e) : kEntryExitSizeWithoutTimes));
}

// The lines the sign shows, then the stored text of the slots after them
// (hiddenLines, else the vanilla underscores).
void AppendRoadsign(const core::JsonValue& effect, std::vector<uint8_t>& payload) {
    RoadsignStream r = {};
    ReadFloats(effect, "size", r.size, 2);
    ReadFloats(effect, "rotation", r.rotation, 3);
    const core::JsonValue* lines = effect.Find("lines");
    const core::JsonValue* hidden = effect.Find("hiddenLines");
    const size_t count = lines ? lines->Items().size() : 0;
    int chars = 0;
    for (int i = 0; i < 4; ++i) {
        chars = kCharsPerLine[i] == static_cast<int>(effect.NumberOr("charsPerLine", 16.0))
                    ? i
                    : chars;
    }
    const int palette = Value(effect, "palette", model::kPaletteNames, 0);
    const int unnamed = static_cast<int>(effect.NumberOr("legacyFlags", 0.0));
    r.flags = static_cast<uint16_t>((count & 3) | chars << 2 | palette << 4 |
                                    (unnamed & ~model::kRoadsignLayoutBits));
    for (size_t i = 0; i < kRoadsignLines; ++i) {
        if (i < count) {
            CopyName(r.text[i], lines->Items()[i].AsString(""));
        } else if (hidden && i - count < hidden->Items().size()) {
            CopyName(r.text[i], hidden->Items()[i - count].AsString(""));
        } else {
            std::memset(r.text[i], kRoadsignFiller, sizeof(r.text[i]));
        }
    }
    Append(payload, r);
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
        AppendAttractor(effect, payload);
    } else if (name == "sunGlare") {
        type = kSunGlare;
    } else if (name == "interior") {
        type = kInterior;
        AppendInterior(effect, payload);
    } else if (name == "enex") {
        type = kEntryExit;
        AppendEntryExit(effect, payload);
    } else if (name == "roadsign") {
        type = kRoadsign;
        AppendRoadsign(effect, payload);
    } else if (name == "triggerPoint") {
        type = kTriggerPoint;
        Append(payload, static_cast<int32_t>(effect.NumberOr("id", 0.0)));
    } else if (name == "cover") {
        type = kCover;
        CoverStream c = {};
        ReadFloats(effect, "direction", c.direction, 2);
        c.usage = static_cast<uint8_t>(Value(effect, "usage", model::kCoverUsageNames, 0));
        Append(payload, c);
    } else if (name == "escalator") {
        type = kEscalator;
        EscalatorStream e = {};
        ReadPoint(effect, "bottom", position, e.bottom);
        ReadPoint(effect, "top", position, e.top);
        ReadPoint(effect, "end", position, e.end);
        e.direction =
            static_cast<uint8_t>(Value(effect, "direction", model::kEscalatorDirectionNames, 0));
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
            payload = model::LightPayload(node, *corona);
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
