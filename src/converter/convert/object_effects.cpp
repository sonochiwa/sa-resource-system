#include "converter/convert/object_effects.h"

#include "converter/convert/effect_builder.h"
#include "converter/convert/transform.h"
#include "converter/json_writer.h"

#include <iterator>
#include <variant>

namespace convert {

namespace {

constexpr const char* kAttractorNames[] = {"atm",     "seat",          "stop",   "pizza",
                                           "shelter", "triggerScript", "lookAt", "scripted",
                                           "park",    "step"};
constexpr const char* kInteriorNames[] = {"shop",       "office",   "lounge",
                                          "bedroom",    "kitchen",  "bathroom",
                                          "offLicence", "hotelRoom", "misc"};
constexpr uint8_t kInteriorTest = 99;
constexpr const char* kCoverUsages[] = {"lowCover", "wallToLeft", "wallToRight"};
constexpr const char* kEscalatorDirections[] = {"down", "up"};
constexpr const char* kPaletteNames[] = {"white", "black", "grey", "red"};

struct NamedBit {
    uint16_t bit;
    const char* name;
};

constexpr NamedBit kEntryExitFlags[] = {
    {0x0001, "unknownInterior"},   {0x0002, "unknownPairing"},      {0x0004, "createLinkedPair"},
    {0x0008, "rewardInterior"},    {0x0010, "usedRewardEntrance"}, {0x0020, "carsAndAircraft"},
    {0x0040, "bikesAndMotorcycles"}, {0x0080, "disableOnFoot"},    {0x0100, "acceptNpcGroup"},
    {0x0200, "foodDateFlag"},      {0x0400, "timedEffect"},         {0x0800, "disableExit"},
    {0x1000, "burglaryAccess"},    {0x2000, "enteredWithoutExit"},  {0x4000, "enableAccess"},
    {0x8000, "deleteEnex"},
};

void WriteVec2(JsonWriter& json, const char* key, const formats::Vec2& value) {
    json.BeginArrayField(key);
    json.Float(value.x);
    json.Float(value.y);
    json.EndArray();
}

void WriteVec3(JsonWriter& json, const char* key, const formats::Vec3& value) {
    json.BeginArrayField(key);
    json.Float(value.x);
    json.Float(value.y);
    json.Float(value.z);
    json.EndArray();
}

// The difference of two floats is exact in double precision, and adding it
// back to the position in double gives the stored value exactly; a float
// offset cannot always do that.
void WriteOffset(JsonWriter& json, const char* key, const formats::Vec3& position,
                 const formats::Vec3& target) {
    json.BeginArrayField(key);
    json.ExactDouble(static_cast<double>(target.x) - position.x);
    json.ExactDouble(static_cast<double>(target.y) - position.y);
    json.ExactDouble(static_cast<double>(target.z) - position.z);
    json.EndArray();
}

template <size_t N>
void WriteSigned(JsonWriter& json, const char* key, const int8_t* values) {
    json.BeginArrayField(key);
    for (size_t i = 0; i < N; ++i) {
        json.Int(values[i]);
    }
    json.EndArray();
}

bool WriteAttractor(JsonWriter& json, const formats::PedAttractorEffect& effect,
                    const std::string& label, std::vector<std::string>& notes) {
    if (effect.type < 0 || static_cast<size_t>(effect.type) >= std::size(kAttractorNames)) {
        notes.push_back(label + ": attractor type " + std::to_string(effect.type) +
                        " has no name; dropped");
        return false;
    }
    json.StringField("attractor", kAttractorNames[effect.type]);
    WriteVec3(json, "queueDir", effect.queueDirection);
    WriteVec3(json, "useDir", effect.useDirection);
    WriteVec3(json, "forwardDir", effect.forwardDirection);
    if (!effect.script.empty()) {
        json.StringField("script", effect.script);
    }
    json.IntField("probability", effect.probability);
    json.UIntField("flags", static_cast<uint8_t>(effect.flags));
    json.UIntField("unknown1", static_cast<uint8_t>(effect.lookAt));
    if (effect.probability < 0 || effect.probability > 255 || (effect.flags >> 8) != 0 ||
        (effect.lookAt >> 8) != 0) {
        notes.push_back(label + ": attractor probability or bytes outside 0-255");
    }
    return true;
}

bool WriteInterior(JsonWriter& json, const formats::InteriorEffect& effect,
                   const std::string& label, std::vector<std::string>& notes) {
    const char* type = effect.type < std::size(kInteriorNames) ? kInteriorNames[effect.type]
                       : effect.type == kInteriorTest            ? "test"
                                                                 : nullptr;
    if (type == nullptr) {
        notes.push_back(label + ": interior type " + std::to_string(effect.type) +
                        " has no name; dropped");
        return false;
    }
    json.StringField("interior", type);
    json.IntField("group", effect.group);
    json.UIntField("width", effect.width);
    json.UIntField("depth", effect.depth);
    json.UIntField("height", effect.height);
    json.IntField("door", effect.door);
    WriteSigned<2>(json, "leftDoor", &effect.doorLimits[0]);
    WriteSigned<2>(json, "rightDoor", &effect.doorLimits[2]);
    WriteSigned<2>(json, "topDoor", &effect.doorLimits[4]);
    WriteSigned<2>(json, "leftWindow", &effect.windowLimits[0]);
    WriteSigned<2>(json, "rightWindow", &effect.windowLimits[2]);
    WriteSigned<2>(json, "topWindow", &effect.windowLimits[4]);
    WriteSigned<3>(json, "noGoLeft", effect.noGoLeft.data());
    WriteSigned<3>(json, "noGoBottom", effect.noGoBottom.data());
    WriteSigned<3>(json, "noGoWidth", effect.noGoWidth.data());
    WriteSigned<3>(json, "noGoDepth", effect.noGoDepth.data());
    json.UIntField("seed", effect.seed);
    json.UIntField("status", effect.status);
    json.FloatField("rotation", effect.rotation);
    return true;
}

bool WriteEntryExit(JsonWriter& json, const formats::EntryExitEffect& effect,
                    const std::string& label, std::vector<std::string>& notes) {
    json.StringField("name", effect.name);
    json.IntField("interior", effect.interior);
    json.FloatField("enterAngle", effect.enterAngle);
    WriteVec2(json, "radius", effect.radius);
    WriteVec3(json, "exitPosition", effect.exitPosition);
    json.FloatField("exitAngle", effect.exitAngle);
    json.UIntField("skyColor", effect.skyColour);
    if (effect.hasTimes) {
        json.UIntField("timeOn", effect.timeOn);
        json.UIntField("timeOff", effect.timeOff);
    } else {
        notes.push_back(label + ": entry/exit without times; written as 0-24");
    }
    json.BeginArrayField("flags");
    for (const NamedBit& flag : kEntryExitFlags) {
        if ((effect.flags & flag.bit) != 0) {
            json.String(flag.name);
        }
    }
    json.EndArray();
    return true;
}

bool WriteRoadsign(JsonWriter& json, const formats::RoadsignEffect& effect,
                   const std::string& label, std::vector<std::string>& notes) {
    WriteVec2(json, "size", effect.size);
    WriteVec3(json, "rotation", effect.rotation);
    json.BeginArrayField("lines");
    for (size_t i = 0; i < effect.lineCount && i < effect.lines.size(); ++i) {
        json.String(effect.lines[i]);
    }
    json.EndArray();
    for (size_t i = effect.lineCount; i < effect.lines.size(); ++i) {
        if (!effect.lines[i].empty()) {
            notes.push_back(label + ": road sign text beyond the line count dropped");
            break;
        }
    }
    json.UIntField("charsPerLine", effect.charsPerLine);
    json.StringField("palette", kPaletteNames[effect.palette & 3]);
    if ((effect.flags >> 6) != 0) {
        notes.push_back(label + ": road sign flag bits above 5 dropped");
    }
    return true;
}

bool WriteEscalator(JsonWriter& json, const formats::EscalatorEffect& effect,
                    const formats::Vec3& position, const std::string& label,
                    std::vector<std::string>& notes) {
    WriteOffset(json, "bottom", position, effect.bottom);
    WriteOffset(json, "top", position, effect.top);
    WriteOffset(json, "end", position, effect.end);
    if (effect.direction >= std::size(kEscalatorDirections)) {
        notes.push_back(label + ": escalator direction " + std::to_string(effect.direction) +
                        " written as up");
    }
    json.StringField("direction", kEscalatorDirections[effect.direction != 0 ? 1 : 0]);
    return true;
}

// The effect object's fields after "type"; false when the entry is dropped.
bool WriteFields(JsonWriter& json, const formats::Effect2d& effect, const std::string& label,
                 std::vector<std::string>& notes) {
    if (const auto* particle = std::get_if<formats::ParticleEffect>(&effect.data)) {
        if (particle->name.empty()) {
            notes.push_back(label + ": particle without an FX name kept with an empty fx");
        }
        json.StringField("fx", particle->name);
        return true;
    }
    if (const auto* attractor = std::get_if<formats::PedAttractorEffect>(&effect.data)) {
        return WriteAttractor(json, *attractor, label, notes);
    }
    if (std::holds_alternative<formats::SunGlareEffect>(effect.data)) {
        return true;
    }
    if (const auto* interior = std::get_if<formats::InteriorEffect>(&effect.data)) {
        return WriteInterior(json, *interior, label, notes);
    }
    if (const auto* entry = std::get_if<formats::EntryExitEffect>(&effect.data)) {
        return WriteEntryExit(json, *entry, label, notes);
    }
    if (const auto* sign = std::get_if<formats::RoadsignEffect>(&effect.data)) {
        return WriteRoadsign(json, *sign, label, notes);
    }
    if (const auto* trigger = std::get_if<formats::TriggerPointEffect>(&effect.data)) {
        json.IntField("id", trigger->id);
        return true;
    }
    if (const auto* cover = std::get_if<formats::CoverPointEffect>(&effect.data)) {
        WriteVec2(json, "direction", cover->direction);
        if (cover->usage >= std::size(kCoverUsages)) {
            notes.push_back(label + ": cover usage " + std::to_string(cover->usage) +
                            " has no name; dropped");
            return false;
        }
        json.StringField("usage", kCoverUsages[cover->usage]);
        return true;
    }
    if (const auto* escalator = std::get_if<formats::EscalatorEffect>(&effect.data)) {
        return WriteEscalator(json, *escalator, effect.position, label, notes);
    }
    notes.push_back(label + ": 2dfx type " + std::to_string(effect.type) + " dropped");
    return false;
}

const char* EffectTypeKey(uint32_t type) {
    switch (static_cast<formats::EffectType>(type)) {
    case formats::EffectType::Particle:
        return "particle";
    case formats::EffectType::PedAttractor:
        return "attractor";
    case formats::EffectType::SunGlare:
        return "sunGlare";
    case formats::EffectType::Interior:
        return "interior";
    case formats::EffectType::EntryExit:
        return "enex";
    case formats::EffectType::Roadsign:
        return "roadsign";
    case formats::EffectType::TriggerPoint:
        return "triggerPoint";
    case formats::EffectType::CoverPoint:
        return "cover";
    case formats::EffectType::Escalator:
        return "escalator";
    default:
        return nullptr;
    }
}

}

void BuildObjectEffects(gltf::Document& document, const std::vector<formats::Effect2d>& effects,
                        int rootNode, const std::string& where, std::vector<std::string>& notes) {
    for (size_t i = 0; i < effects.size(); ++i) {
        const formats::Effect2d& effect = effects[i];
        const std::string label = where + " effect " + std::to_string(i);
        if (std::holds_alternative<formats::LightEffect>(effect.data)) {
            BuildEffects(document, {effect}, rootNode, label, notes);
            continue;
        }
        const char* type = EffectTypeKey(effect.type);
        JsonWriter json(true);
        json.BeginObject();
        json.BeginObjectField("gtasa");
        json.BeginObjectField("effect");
        json.StringField("type", type != nullptr ? type : "");
        if (type == nullptr) {
            notes.push_back(label + ": 2dfx type " + std::to_string(effect.type) + " dropped");
            continue;
        }
        if (!WriteFields(json, effect, label, notes)) {
            continue;
        }
        json.EndObject();
        json.EndObject();
        json.EndObject();
        gltf::Node node;
        node.name = std::string(type) + " " + std::to_string(i);
        node.translation = GtaToGltf(effect.position.x, effect.position.y, effect.position.z);
        node.extras = json.Text();
        const int index = document.AddNode(std::move(node));
        document.nodes[static_cast<size_t>(rootNode)].children.push_back(index);
    }
}

}
