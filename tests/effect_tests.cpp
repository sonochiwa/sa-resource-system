#include "effect_tests.h"

#include "converter/convert/object_effects.h"
#include "converter/formats/effect2d.h"
#include "converter/gltf/gltf_document.h"
#include "converter/validate/json_schema.h"
#include "converter/validate/report.h"
#include "converter/validate/schemas.h"
#include "converter/validate/validate_input.h"
#include "converter/validate/validation.h"
#include "core/json.h"
#include "model/gltf_document.h"
#include "object/object_effects.h"
#include "test_support.h"
#include "vehicle/vehicle_effects.h"
#include "vehicle/vehicle_tree.h"

#include "cgltf.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <variant>
#include <vector>

namespace tests {
namespace {

// Vanilla-shaped 2dfx entries with the values the schema has no name for:
// unnamed light flag bits, flash and flare bytes past their tables, the
// 76-byte light form, road sign text past the line count and flag bits
// above the layout, an entry without times, and cover, escalator, attractor
// and interior values without names.
std::vector<formats::Effect2d> UnusualEffects() {
    std::vector<formats::Effect2d> effects(7);
    formats::LightEffect light;
    light.colour = {200, 100, 50, 7};
    light.coronaFarClip = 150.0f;
    light.coronaSize = 1.5f;
    light.flashType = 20;
    light.flareType = 5;
    light.flags = 0xE041;
    light.coronaTexture = "coronastar";
    effects[0] = {{1.0f, 2.0f, 3.0f}, 0, 76, light};
    formats::RoadsignEffect sign;
    sign.size = {2.0f, 1.0f};
    sign.flags = 0x0142;
    sign.lineCount = 2;
    sign.charsPerLine = 16;
    sign.lines = {"LOS SANTOS", "2", "old text", "________________"};
    effects[1] = {{0.0f, 0.0f, 1.0f}, 7, 88, sign};
    formats::EntryExitEffect enex;
    enex.radius = {1.0f, 1.0f};
    enex.interior = 3;
    enex.flags = 0x04;
    enex.name = "GYM1";
    effects[2] = {{5.0f, 0.0f, 0.0f}, 6, 40, enex};
    formats::CoverPointEffect cover;
    cover.direction = {1.0f, 0.0f};
    cover.usage = 7;
    effects[3] = {{0.5f, 0.5f, 0.0f}, 9, 12, cover};
    formats::EscalatorEffect escalator;
    escalator.bottom = {1.0f, 0.0f, 0.0f};
    escalator.top = {1.0f, 5.0f, 3.0f};
    escalator.end = {1.0f, 6.0f, 3.0f};
    escalator.direction = 5;
    effects[4] = {{1.0f, 0.0f, 0.0f}, 10, 40, escalator};
    formats::PedAttractorEffect attractor;
    attractor.type = 12;
    attractor.probability = 50;
    effects[5] = {{0.0f, 1.0f, 0.0f}, 3, 56, attractor};
    formats::InteriorEffect interior;
    interior.type = 50;
    interior.width = 4;
    effects[6] = {{0.0f, 0.0f, 0.0f}, 5, 36, interior};
    return effects;
}

// The converter's nodes as the loader sees them, then the loader's stream
// read back by the converter's 2dfx parser.
std::vector<formats::Effect2d> RoundTrip(const std::vector<formats::Effect2d>& effects,
                                         std::vector<std::string>& extras) {
    gltf::Document document;
    gltf::Node root;
    document.AddNode(std::move(root));
    std::vector<std::string> notes;
    convert::BuildObjectEffects(document, effects, 0, "test", notes);
    std::vector<cgltf_light> lights(document.lights.size());
    for (size_t i = 0; i < lights.size(); ++i) {
        std::memcpy(lights[i].color, document.lights[i].color.data(), sizeof(lights[i].color));
    }
    for (size_t i = 1; i < document.nodes.size(); ++i) {
        extras.push_back(document.nodes[i].extras);
    }
    std::vector<cgltf_node> nodes(document.nodes.size());
    std::vector<object::DataNode> data;
    for (size_t i = 1; i < document.nodes.size(); ++i) {
        const gltf::Node& source = document.nodes[i];
        nodes[i].extras.data = extras[i - 1].data();
        nodes[i].light = source.light >= 0 ? &lights[static_cast<size_t>(source.light)] : nullptr;
        model::Mat4 world = model::Identity();
        world.m[12] = source.translation[0];
        world.m[13] = -source.translation[2];
        world.m[14] = source.translation[1];
        data.push_back({&nodes[i], world, 0});
    }
    const std::vector<uint8_t> stream = object::BuildEffectStream(data);
    std::vector<formats::Effect2d> result;
    formats::ParseEffects2d(formats::ByteSpan{stream.data(), stream.size()}, result);
    return result;
}

void TestEffectRoundTrip() {
    const std::vector<formats::Effect2d> effects = UnusualEffects();
    std::vector<std::string> extras;
    const std::vector<formats::Effect2d> back = RoundTrip(effects, extras);
    Check(back.size() == effects.size(), "every 2dfx entry comes back");
    if (back.size() != effects.size()) {
        return;
    }
    const auto& light = std::get<formats::LightEffect>(back[0].data);
    Check(light.flags == 0xE041 && light.flashType == 20 && light.flareType == 5,
          "unnamed light flag bits and flash and flare bytes round-trip");
    Check(back[0].payloadSize == 76 && !light.hasDirection && light.colour.a == 7,
          "a light without a direction stays in the 76-byte form");
    const auto& sign = std::get<formats::RoadsignEffect>(back[1].data);
    Check(sign.flags == 0x0142 && sign.lines[2] == "old text" &&
              sign.lines[3] == "________________" && sign.lines[0] == "LOS SANTOS",
          "road sign text past the line count and flag bits above 5 round-trip");
    const auto& enex = std::get<formats::EntryExitEffect>(back[2].data);
    Check(!enex.hasTimes && back[2].payloadSize == 40 && enex.name == "GYM1" && enex.flags == 4,
          "an entry without times stays in the 40-byte form");
    Check(std::get<formats::CoverPointEffect>(back[3].data).usage == 7,
          "a cover usage without a name round-trips");
    const auto& escalator = std::get<formats::EscalatorEffect>(back[4].data);
    Check(escalator.direction == 5 && escalator.top.y == 5.0f,
          "an escalator direction above 1 round-trips");
    Check(std::get<formats::PedAttractorEffect>(back[5].data).type == 12,
          "an attractor type without a name round-trips");
    Check(std::get<formats::InteriorEffect>(back[6].data).type == 50,
          "an interior type without a name round-trips");
    validate::Schemas schemas;
    std::string error;
    Check(validate::LoadSchemas(schemas, error), "embedded schemas load: " + error);
    for (const std::string& text : extras) {
        core::JsonValue value;
        core::ParseJson(text.data(), text.size(), value, error);
        std::vector<validate::SchemaIssue> issues;
        schemas.extras.Validate(*value.Find("gtasa"), "#/$defs/node", issues);
        Check(issues.empty(), "the converter's effect extras pass the schema: " + text);
    }
}

// A vehicle with a particle, an attractor and a corona light, in that node
// order, below the root next to the chassis.
std::string VehicleEffectsGlb() {
    return MakeGlb(
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
        R"("extensionsUsed":["KHR_lights_punctual"],"extensions":{"KHR_lights_punctual":)"
        R"({"lights":[{"type":"point","color":[1,1,1]}]}},)"
        R"("nodes":[{"name":"car","children":[1,2,3,4],)"
        R"("extras":{"gtasa":{"role":"root","formatVersion":1}}},)"
        R"({"name":"chassis","extras":{"gtasa":{"role":"chassis"}}},)"
        R"({"name":"smoke","translation":[0,1,0],)"
        R"("extras":{"gtasa":{"effect":{"type":"particle","fx":"exhale"}}}},)"
        R"({"name":"queue","translation":[1,0,0],"extras":{"gtasa":{"effect":)"
        R"({"type":"attractor","attractor":"atm","queueDir":[0,1,0],"useDir":[0,1,0],)"
        R"("forwardDir":[0,1,0]}}}},)"
        R"({"name":"lamp","translation":[0,0,-2],"extensions":{"KHR_lights_punctual":)"
        R"({"light":0}},"extras":{"gtasa":{"corona":{"coronaTexture":"coronastar",)"
        R"("coronaSize":1,"coronaFarClip":100}}}}]})");
}

// format.md 7.1: the vehicle loader writes every 2dfx type in node order, as
// a vehicle DFF carries them, and validate reports the types the game never
// uses on a vehicle.
void TestVehicleEffects() {
    const std::wstring mod = TemporaryDirectory(L"effects_vehicle");
    const std::wstring folder = mod + L"\\vehicles\\fxcar";
    WriteFile(folder + L"\\asset.json",
              R"({"formatVersion":1,"type":"vehicle","vehicleType":"automobile"})");
    WriteFile(folder + L"\\fxcar.glb", VehicleEffectsGlb());
    model::GltfDocument document;
    vehicle::VehicleTree tree;
    std::string error;
    if (!document.Load(folder + L"\\fxcar.glb", error) ||
        !vehicle::BuildVehicleTree(document, vehicle::VehicleClass::kAutomobile, tree, error)) {
        Check(false, "the vehicle effect glb loads: " + error);
        return;
    }
    const std::vector<uint8_t> stream = vehicle::BuildEffectStream(tree);
    std::vector<formats::Effect2d> effects;
    formats::ParseEffects2d(formats::ByteSpan{stream.data(), stream.size()}, effects);
    Check(effects.size() == 3 && effects[0].type == 1 && effects[1].type == 3 &&
              effects[2].type == 0 && effects[0].position.z == 1.0f &&
              effects[2].position.y == 2.0f,
          "a vehicle keeps its particle, attractor and light in node order");
    validate::Schemas schemas;
    validate::InputOptions options;
    options.path = mod;
    validate::ValidationInput input;
    validate::Report report;
    if (!validate::LoadSchemas(schemas, error) || !validate::ResolveInput(options, input, error)) {
        Check(false, "the vehicle effect mod validates: " + error);
        return;
    }
    validate::Validate(input, schemas, report);
    validate::ReleaseInput(input);
    std::vector<std::string> unused;
    for (const validate::Diagnostic& d : report.Diagnostics()) {
        if (d.severity == validate::Severity::kWarning &&
            d.message.find("on a vehicle") != std::string::npos) {
            unused.push_back(d.subject + ": " + d.message);
        }
    }
    Check(unused.size() == 1 && unused[0].find("attractor") != std::string::npos,
          "only the attractor is reported as unused on a vehicle");
}

}  // namespace

void RunEffectTests() {
    std::printf("effects\n");
    TestEffectRoundTrip();
    TestVehicleEffects();
}

}  // namespace tests
