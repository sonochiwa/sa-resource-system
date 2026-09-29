#include "converter/convert/effect_builder.h"

#include "converter/convert/colour_space.h"
#include "converter/convert/transform.h"
#include "converter/json_writer.h"
#include "model/effect_values.h"

#include <variant>

namespace convert {

namespace {

constexpr float kDirectionScale = 100.0f;

void WriteFlags(JsonWriter& json, uint16_t flags) {
    json.BeginArrayField("flags");
    for (const model::EffectBit& flag : model::kLightFlagBits) {
        if ((flags & flag.bit) != 0) {
            json.String(flag.name);
        }
    }
    json.EndArray();
    if ((flags & model::kUnnamedLightFlags) != 0) {
        json.UIntField("legacyFlags", flags & model::kUnnamedLightFlags);
    }
}

std::string CoronaExtras(const formats::LightEffect& light) {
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
    WriteEnumValue(json, "flash", light.flashType, model::kFlashNames);
    json.BoolField("reflection", light.coronaReflection != 0);
    WriteEnumValue(json, "flare", light.flareType, model::kFlareNames);
    json.UIntField("fogType", (light.flags & model::kFogTypeMask) >> model::kFogTypeShift);
    WriteFlags(json, light.flags);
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
        node.extras = CoronaExtras(*light);
        const int index = document.AddNode(std::move(node));
        document.nodes[static_cast<size_t>(rootNode)].children.push_back(index);
    }
}

}
