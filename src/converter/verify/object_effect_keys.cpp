#include "converter/verify/object_effect_keys.h"

#include "converter/convert/colour_space.h"
#include "converter/verify/object_state.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <cmath>
#include <cstdio>
#include <iterator>
#include <variant>

namespace verify {

namespace {

constexpr const char* kAttractorNames[] = {"atm",     "seat",          "stop",   "pizza",
                                           "shelter", "triggerScript", "lookAt", "scripted",
                                           "park",    "step"};
constexpr const char* kInteriorNames[] = {"shop",       "office",   "lounge",
                                          "bedroom",    "kitchen",  "bathroom",
                                          "offLicence", "hotelRoom", "misc"};
constexpr int kInteriorTest = 99;
constexpr const char* kCoverUsages[] = {"lowCover", "wallToLeft", "wallToRight"};
constexpr const char* kPaletteNames[] = {"white", "black", "grey", "red"};
constexpr const char* kFlashNames[] = {
    "constant", "random",   "randomWhenWet", "anim4x",  "anim2x",  "anim1x",  "unknown6",
    "trafficLight", "trainCrossing", "bridge", "onlyRain", "on5Off5", "on6Off4", "on4Off6",
};
constexpr const char* kFlareNames[] = {"none", "sun", "headlights"};
// Roadsign flags: characters per line 16, 2, 4, 8 are stored as 0-3.
constexpr int kCharsPerLine[] = {16, 2, 4, 8};

struct NamedBit {
    int bit;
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

std::string N(float value) {
    return ExactNumber(value);
}

std::string Vec(const formats::Vec3& v) {
    return "(" + N(v.x) + " " + N(v.y) + " " + N(v.z) + ")";
}

std::string Vec(const formats::Vec2& v) {
    return "(" + N(v.x) + " " + N(v.y) + ")";
}

std::string Vec(const std::array<float, 3>& v) {
    return "(" + N(v[0]) + " " + N(v[1]) + " " + N(v[2]) + ")";
}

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
int Bits(const NamedBit (&bits)[Count], const JsonValue* names) {
    int result = 0;
    for (size_t i = 0; names != nullptr && i < names->items.size(); ++i) {
        for (const NamedBit& bit : bits) {
            result |= names->items[i].text == bit.name ? bit.bit : 0;
        }
    }
    return result;
}

float F(const JsonValue& object, const char* key, double fallback) {
    return static_cast<float>(object.NumberOr(key, fallback));
}

int I(const JsonValue& object, const char* key, double fallback) {
    return static_cast<int>(object.NumberOr(key, fallback));
}

formats::Vec3 V3(const JsonValue& object, const char* key) {
    formats::Vec3 value;
    const JsonValue* array = object.Find(key);
    if (array != nullptr && array->items.size() == 3) {
        value = {static_cast<float>(array->items[0].number),
                 static_cast<float>(array->items[1].number),
                 static_cast<float>(array->items[2].number)};
    }
    return value;
}

formats::Vec2 V2(const JsonValue& object, const char* key) {
    formats::Vec2 value;
    const JsonValue* array = object.Find(key);
    if (array != nullptr && array->items.size() == 2) {
        value = {static_cast<float>(array->items[0].number),
                 static_cast<float>(array->items[1].number)};
    }
    return value;
}

std::string Signed(const JsonValue& object, const char* key, size_t count) {
    std::string text;
    const JsonValue* array = object.Find(key);
    for (size_t i = 0; i < count; ++i) {
        const int value = array != nullptr && i < array->items.size()
                              ? static_cast<int>(array->items[i].number)
                              : -1;
        text += " " + std::to_string(value);
    }
    return text;
}

std::string Line(const formats::LightEffect& light, const std::string& position) {
    std::string key = "light " + position;
    key += " rgba=" + std::to_string(light.colour.r) + "," + std::to_string(light.colour.g) + "," +
           std::to_string(light.colour.b) + "," + std::to_string(light.colour.a);
    key += " far=" + N(light.coronaFarClip) + " range=" + N(light.pointLightRange) +
           " size=" + N(light.coronaSize) + " shadow=" + N(light.shadowSize);
    key += " flash=" + std::to_string(light.flashType) +
           " refl=" + std::to_string(light.coronaReflection) +
           " flare=" + std::to_string(light.flareType) +
           " mult=" + std::to_string(light.shadowColourMultiplier) +
           " flags=" + std::to_string(light.flags);
    key += " corona=" + light.coronaTexture + " shadowtex=" + light.shadowTexture +
           " z=" + std::to_string(light.shadowZDistance);
    key += " dir=" + std::to_string(light.direction[0]) + "," + std::to_string(light.direction[1]) +
           "," + std::to_string(light.direction[2]);
    return key;
}

std::string InteriorLine(const formats::InteriorEffect& e, const std::string& position) {
    std::string key = "interior " + position + " type=" + std::to_string(e.type) +
                      " group=" + std::to_string(e.group) + " size=" + std::to_string(e.width) +
                      "," + std::to_string(e.depth) + "," + std::to_string(e.height) +
                      " door=" + std::to_string(e.door) + " limits";
    for (int8_t value : e.doorLimits) {
        key += " " + std::to_string(value);
    }
    for (int8_t value : e.windowLimits) {
        key += " " + std::to_string(value);
    }
    key += " nogo";
    for (const auto* values : {&e.noGoLeft, &e.noGoBottom, &e.noGoWidth, &e.noGoDepth}) {
        for (int8_t value : *values) {
            key += " " + std::to_string(value);
        }
    }
    return key + " seed=" + std::to_string(e.seed) + " status=" + std::to_string(e.status) +
           " rot=" + N(e.rotation);
}

}

std::string ExactNumber(float value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.9g", static_cast<double>(value));
    return text;
}

std::string EffectKey(const formats::Effect2d& effect) {
    const std::string position = Vec(effect.position);
    if (const auto* light = std::get_if<formats::LightEffect>(&effect.data)) {
        return Line(*light, position);
    }
    if (const auto* particle = std::get_if<formats::ParticleEffect>(&effect.data)) {
        return "particle " + position + " fx=" + particle->name;
    }
    if (const auto* a = std::get_if<formats::PedAttractorEffect>(&effect.data)) {
        return "attractor " + position + " type=" + std::to_string(a->type) +
               " q=" + Vec(a->queueDirection) + " u=" + Vec(a->useDirection) +
               " f=" + Vec(a->forwardDirection) + " script=" + a->script +
               " prob=" + std::to_string(a->probability) + " unk1=" + std::to_string(a->lookAt) +
               " flags=" + std::to_string(a->flags);
    }
    if (std::holds_alternative<formats::SunGlareEffect>(effect.data)) {
        return "sunGlare " + position;
    }
    if (const auto* interior = std::get_if<formats::InteriorEffect>(&effect.data)) {
        return InteriorLine(*interior, position);
    }
    if (const auto* e = std::get_if<formats::EntryExitEffect>(&effect.data)) {
        return "enex " + position + " enter=" + N(e->enterAngle) + " radius=" + Vec(e->radius) +
               " exit=" + Vec(e->exitPosition) + " exitAngle=" + N(e->exitAngle) +
               " interior=" + std::to_string(e->interior) + " flags=" + std::to_string(e->flags) +
               " sky=" + std::to_string(e->skyColour) + " name=" + e->name +
               " times=" + std::to_string(e->hasTimes ? e->timeOn : 0) + "," +
               std::to_string(e->hasTimes ? e->timeOff : 24);
    }
    if (const auto* sign = std::get_if<formats::RoadsignEffect>(&effect.data)) {
        std::string key = "roadsign " + position + " size=" + Vec(sign->size) +
                          " rot=" + Vec(sign->rotation) +
                          " flags=" + std::to_string(sign->flags & 0x3F);
        for (size_t i = 0; i < sign->lineCount && i < sign->lines.size(); ++i) {
            key += " [" + sign->lines[i] + "]";
        }
        return key;
    }
    if (const auto* trigger = std::get_if<formats::TriggerPointEffect>(&effect.data)) {
        return "triggerPoint " + position + " id=" + std::to_string(trigger->id);
    }
    if (const auto* cover = std::get_if<formats::CoverPointEffect>(&effect.data)) {
        return "cover " + position + " dir=" + Vec(cover->direction) +
               " usage=" + std::to_string(cover->usage);
    }
    if (const auto* escalator = std::get_if<formats::EscalatorEffect>(&effect.data)) {
        return "escalator " + position + " bottom=" + Vec(escalator->bottom) +
               " top=" + Vec(escalator->top) + " end=" + Vec(escalator->end) +
               " dir=" + std::to_string(escalator->direction != 0 ? 1 : 0);
    }
    return "type " + std::to_string(effect.type) + " " + position;
}

std::string LightNodeKey(const std::array<float, 3>& position, const cgltf_light* light,
                         const JsonValue& corona, std::vector<std::string>& problems) {
    formats::LightEffect effect;
    if (light == nullptr) {
        problems.push_back("corona node without a KHR_lights_punctual light");
        return "light without KHR light";
    }
    effect.colour = {convert::ToSrgb8(light->color[0]), convert::ToSrgb8(light->color[1]),
                     convert::ToSrgb8(light->color[2]),
                     static_cast<uint8_t>(I(corona, "alpha", 255))};
    effect.coronaFarClip = F(corona, "coronaFarClip", 0.0);
    effect.pointLightRange = F(corona, "pointLightRange", 0.0);
    effect.coronaSize = F(corona, "coronaSize", 0.0);
    effect.shadowSize = F(corona, "shadowSize", 0.0);
    effect.flashType =
        static_cast<uint8_t>(IndexOf(kFlashNames, corona.StringOr("flash", "constant"), 0));
    effect.coronaReflection = corona.BoolOr("reflection", false) ? 1 : 0;
    effect.flareType =
        static_cast<uint8_t>(IndexOf(kFlareNames, corona.StringOr("flare", "none"), 0));
    effect.shadowColourMultiplier = static_cast<uint8_t>(I(corona, "shadowIntensity", 0));
    effect.flags = static_cast<uint16_t>((I(corona, "fogType", 0) << 1 & 0x6) |
                                         Bits(kLightFlags, corona.Find("flags")));
    effect.coronaTexture = corona.StringOr("coronaTexture", "");
    effect.shadowTexture = corona.StringOr("shadowTexture", "");
    effect.shadowZDistance = static_cast<uint8_t>(I(corona, "shadowZDistance", 0));
    const JsonValue* direction = corona.Find("direction");
    for (size_t c = 0; c < 3; ++c) {
        const double value = direction != nullptr && direction->items.size() == 3
                                 ? direction->items[c].number
                                 : (c == 2 ? 1.0 : 0.0);
        effect.direction[c] = static_cast<int8_t>(std::lround(value * 100.0));
    }
    return Line(effect, Vec(position));
}

std::string EffectNodeKey(const std::array<float, 3>& position, const JsonValue& effect,
                          std::vector<std::string>& problems) {
    const std::string type = effect.StringOr("type", "");
    const std::string at = Vec(position);
    if (type == "particle") {
        return "particle " + at + " fx=" + effect.StringOr("fx", "");
    }
    if (type == "attractor") {
        const int kind = IndexOf(kAttractorNames, effect.StringOr("attractor", ""), -1);
        return "attractor " + at + " type=" + std::to_string(kind) + " q=" +
               Vec(V3(effect, "queueDir")) + " u=" + Vec(V3(effect, "useDir")) + " f=" +
               Vec(V3(effect, "forwardDir")) + " script=" + effect.StringOr("script", "") +
               " prob=" + std::to_string(I(effect, "probability", 0)) +
               " unk1=" + std::to_string(I(effect, "unknown1", 0)) +
               " flags=" + std::to_string(I(effect, "flags", 0));
    }
    if (type == "sunGlare") {
        return "sunGlare " + at;
    }
    if (type == "interior") {
        const std::string name = effect.StringOr("interior", "");
        const int kind = name == "test" ? kInteriorTest : IndexOf(kInteriorNames, name, -1);
        std::string key = "interior " + at + " type=" + std::to_string(kind) +
                          " group=" + std::to_string(I(effect, "group", 0)) +
                          " size=" + std::to_string(I(effect, "width", 0)) + "," +
                          std::to_string(I(effect, "depth", 0)) + "," +
                          std::to_string(I(effect, "height", 0)) +
                          " door=" + std::to_string(I(effect, "door", -1)) + " limits";
        for (const char* limits :
             {"leftDoor", "rightDoor", "topDoor", "leftWindow", "rightWindow", "topWindow"}) {
            key += Signed(effect, limits, 2);
        }
        key += " nogo";
        for (const char* nogo : {"noGoLeft", "noGoBottom", "noGoWidth", "noGoDepth"}) {
            key += Signed(effect, nogo, 3);
        }
        return key + " seed=" + std::to_string(I(effect, "seed", 0)) +
               " status=" + std::to_string(I(effect, "status", 0)) +
               " rot=" + N(F(effect, "rotation", 0.0));
    }
    if (type == "enex") {
        return "enex " + at + " enter=" + N(F(effect, "enterAngle", 0.0)) +
               " radius=" + Vec(V2(effect, "radius")) + " exit=" + Vec(V3(effect, "exitPosition")) +
               " exitAngle=" + N(F(effect, "exitAngle", 0.0)) +
               " interior=" + std::to_string(I(effect, "interior", 0)) +
               " flags=" + std::to_string(Bits(kEntryExitFlags, effect.Find("flags"))) +
               " sky=" + std::to_string(I(effect, "skyColor", 0)) +
               " name=" + effect.StringOr("name", "") +
               " times=" + std::to_string(I(effect, "timeOn", 0)) + "," +
               std::to_string(I(effect, "timeOff", 24));
    }
    if (type == "roadsign") {
        const JsonValue* lines = effect.Find("lines");
        const size_t count = lines != nullptr ? lines->items.size() : 0;
        int chars = 0;
        for (size_t i = 0; i < std::size(kCharsPerLine); ++i) {
            chars = kCharsPerLine[i] == I(effect, "charsPerLine", 16) ? static_cast<int>(i) : chars;
        }
        const int palette = IndexOf(kPaletteNames, effect.StringOr("palette", "white"), 0);
        const int flags = static_cast<int>(count & 3) | chars << 2 | palette << 4;
        std::string key = "roadsign " + at + " size=" + Vec(V2(effect, "size")) +
                          " rot=" + Vec(V3(effect, "rotation")) + " flags=" + std::to_string(flags);
        for (size_t i = 0; i < count; ++i) {
            key += " [" + lines->items[i].text + "]";
        }
        return key;
    }
    if (type == "triggerPoint") {
        return "triggerPoint " + at + " id=" + std::to_string(I(effect, "id", 0));
    }
    if (type == "cover") {
        return "cover " + at + " dir=" + Vec(V2(effect, "direction")) +
               " usage=" + std::to_string(IndexOf(kCoverUsages, effect.StringOr("usage", ""), -1));
    }
    if (type == "escalator") {
        // The loader adds the offsets in double precision.
        const auto absolute = [&](const char* key) {
            std::array<float, 3> point = position;
            const JsonValue* offset = effect.Find(key);
            for (size_t c = 0; offset != nullptr && c < 3 && c < offset->items.size(); ++c) {
                point[c] = static_cast<float>(position[c] + offset->items[c].number);
            }
            return point;
        };
        return "escalator " + at + " bottom=" + Vec(absolute("bottom")) +
               " top=" + Vec(absolute("top")) + " end=" + Vec(absolute("end")) +
               " dir=" + std::to_string(effect.StringOr("direction", "") == "up" ? 1 : 0);
    }
    problems.push_back("effect type '" + type + "' is unknown");
    return "type " + type + " " + at;
}

}
