#include "converter/convert/effect_builder.h"

#include "converter/convert/colour_space.h"
#include "converter/convert/transform.h"
#include "converter/json_writer.h"

#include <iterator>
#include <variant>

namespace convert {

namespace {

// Light flag bits 1-2 hold the fog type; the others are named flags.
constexpr uint16_t kFogTypeMask = 0x0006;
constexpr int kFogTypeShift = 1;
constexpr float kDirectionScale = 100.0f;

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

void WriteFlags(JsonWriter& json, uint16_t flags, const std::string& where,
                std::vector<std::string>& notes) {
    uint16_t known = kFogTypeMask;
    json.BeginArrayField("flags");
    for (const NamedBit& flag : kLightFlags) {
        known = static_cast<uint16_t>(known | flag.bit);
        if ((flags & flag.bit) != 0) {
            json.String(flag.name);
        }
    }
    json.EndArray();
    if ((flags & ~known) != 0) {
        notes.push_back(where + ": light flag bits " + std::to_string(flags & ~known) +
                        " have no name; dropped");
    }
}

std::string CoronaExtras(const formats::LightEffect& light, const std::string& where,
                         std::vector<std::string>& notes) {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    json.BeginObjectField("corona");
    json.StringField("coronaTexture", light.coronaTexture);
    if (!light.shadowTexture.empty()) {
        json.StringField("shadowTexture", light.shadowTexture);
    }
    json.FloatField("coronaFarClip", light.coronaFarClip);
    json.FloatField("pointLightRange", light.pointLightRange);
    json.FloatField("coronaSize", light.coronaSize);
    json.FloatField("shadowSize", light.shadowSize);
    json.UIntField("shadowIntensity", light.shadowColourMultiplier);
    json.UIntField("shadowZDistance", light.shadowZDistance);
    if (light.flashType < std::size(kFlashNames)) {
        json.StringField("flash", kFlashNames[light.flashType]);
    }
    json.BoolField("reflection", light.coronaReflection != 0);
    if (light.flareType < std::size(kFlareNames)) {
        json.StringField("flare", kFlareNames[light.flareType]);
    }
    json.UIntField("fogType", (light.flags & kFogTypeMask) >> kFogTypeShift);
    WriteFlags(json, light.flags, where, notes);
    if (light.hasDirection) {
        json.BeginArrayField("direction");
        for (int8_t component : light.direction) {
            json.Float(component / kDirectionScale);
        }
        json.EndArray();
    }
    json.UIntField("alpha", light.colour.a);
    json.EndObject();
    json.EndObject();
    json.EndObject();
    return json.Text();
}

}

void BuildEffects(gltf::Document& document, const std::vector<formats::Effect2d>& effects,
                  int rootNode, const std::string& where, std::vector<std::string>& notes) {
    for (size_t i = 0; i < effects.size(); ++i) {
        const formats::Effect2d& effect = effects[i];
        const std::string label = where + " effect " + std::to_string(i);
        const formats::LightEffect* light = std::get_if<formats::LightEffect>(&effect.data);
        if (light == nullptr) {
            notes.push_back(label + ": 2dfx " + formats::EffectTypeName(effect.type) +
                            " is not converted");
            continue;
        }
        if (light->flashType >= std::size(kFlashNames) ||
            light->flareType >= std::size(kFlareNames)) {
            notes.push_back(label + ": flash or flare value outside the enum; dropped");
        }
        gltf::Light khr;
        khr.name = "light " + std::to_string(document.lights.size());
        khr.color = {static_cast<float>(ToLinear(light->colour.r)),
                     static_cast<float>(ToLinear(light->colour.g)),
                     static_cast<float>(ToLinear(light->colour.b))};
        khr.range = light->pointLightRange;
        document.lights.push_back(khr);
        gltf::Node node;
        node.name = khr.name;
        node.light = static_cast<int>(document.lights.size() - 1);
        node.translation = GtaToGltf(effect.position.x, effect.position.y, effect.position.z);
        node.extras = CoronaExtras(*light, label, notes);
        const int index = document.AddNode(std::move(node));
        document.nodes[static_cast<size_t>(rootNode)].children.push_back(index);
    }
}

}
