#include "validate_tests.h"

#include "converter/resource.h"
#include "converter/validate/json_schema.h"
#include "converter/validate/schema_text.h"
#include "converter/validate/schemas.h"
#include "core/json.h"
#include "resource.h"
#include "test_support.h"

#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

namespace tests {
namespace {

using validate::SchemaIssue;

const char kSchema[] = R"({
  "$defs": {
    "side": { "enum": ["lf", "rf", "front", "rear"] },
    "base": { "properties": { "type": { "type": "string" }, "note": { "type": "string" } } },
    "thing": {
      "allOf": [{ "$ref": "#/$defs/base" }],
      "required": ["type"],
      "properties": {
        "side": { "$ref": "#/$defs/side" },
        "count": { "type": "integer", "minimum": 1, "maximum": 6 },
        "name": { "type": "string", "maxLength": 5, "pattern": "^[a-z]+$" },
        "list": { "type": "array", "uniqueItems": true, "maxItems": 3,
                  "items": { "type": "number" } },
        "id": { "oneOf": [{ "type": "integer" }, { "type": "array" }] },
        "role": { "type": "string" },
        "dummy": { "type": "string" },
        "map": { "type": "object", "propertyNames": { "maxLength": 3 } }
      },
      "if": { "properties": { "role": { "const": "dummy" } }, "required": ["role"] },
      "then": { "required": ["dummy"] },
      "else": { "not": { "anyOf": [{ "required": ["dummy"] }] } },
      "unevaluatedProperties": false
    },
    "closed": { "type": "object", "additionalProperties": false,
                "properties": { "a": { "type": "boolean" } } }
  }
})";

core::JsonValue Parse(const std::string& text) {
    core::JsonValue value;
    std::string error;
    Check(core::ParseJson(text.data(), text.size(), value, error), "test JSON parses: " + text);
    return value;
}

std::vector<SchemaIssue> Issues(const validate::JsonSchema& schema, const std::string& pointer,
                                const std::string& instance) {
    std::vector<SchemaIssue> issues;
    schema.Validate(Parse(instance), pointer, issues);
    return issues;
}

bool Has(const std::vector<SchemaIssue>& issues, const std::string& location,
         const std::string& text) {
    for (const SchemaIssue& issue : issues) {
        if (issue.location == location && issue.message.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::string Dump(const std::vector<SchemaIssue>& issues) {
    std::string text;
    for (const SchemaIssue& issue : issues) {
        text += " [" + issue.location + ": " + issue.message + "]";
    }
    return text;
}

void TestKeywords() {
    validate::JsonSchema schema;
    std::string error;
    Check(schema.Load(kSchema, error), "test schema loads: " + error);
    const char* thing = "#/$defs/thing";

    Check(Issues(schema, thing, R"({"type":"x","side":"rf","count":2,"note":"n"})").empty(),
          "a valid instance has no issues" + Dump(Issues(schema, thing, R"({"type":"x"})")));
    const auto side = Issues(schema, thing, R"({"type":"x","side":"RF"})");
    Check(Has(side, "side", "is not an allowed value") && Has(side, "side", "did you mean \"rf\""),
          "enum with a suggestion" + Dump(side));
    Check(Has(Issues(schema, thing, R"({"side":"lf"})"), "", "missing required key \"type\""),
          "required");
    const auto unknown = Issues(schema, thing, R"({"type":"x","sidee":"lf"})");
    Check(unknown.size() == 1 && unknown[0].kind == SchemaIssue::Kind::kUnknownKey &&
              unknown[0].location == "sidee",
          "unevaluatedProperties rejects a key no subschema evaluated" + Dump(unknown));
    Check(Issues(schema, thing, R"({"type":"x","note":"from allOf"})").empty(),
          "keys evaluated through allOf and $ref are not unknown");
    Check(Has(Issues(schema, thing, R"({"type":"x","count":1.5})"), "count", "expected an integer"),
          "integer type");
    Check(Has(Issues(schema, thing, R"({"type":"x","count":7})"), "count", "at most 6"),
          "maximum");
    Check(Has(Issues(schema, thing, R"({"type":"x","name":"toolong"})"), "name", "at most 5"),
          "maxLength");
    Check(Has(Issues(schema, thing, R"({"type":"x","name":"AB"})"), "name", "pattern"),
          "pattern");
    const auto list = Issues(schema, thing, R"({"type":"x","list":[1,1,"a",2]})");
    Check(Has(list, "list", "at most 3") && Has(list, "list[1]", "repeats entry 0") &&
              Has(list, "list[2]", "expected a number"),
          "array keywords" + Dump(list));
    Check(Has(Issues(schema, thing, R"({"type":"x","id":"a"})"), "id",
              "matches none of the allowed forms"),
          "oneOf with no match");
    Check(Has(Issues(schema, thing, R"({"type":"x","role":"dummy"})"), "",
              "when role is \"dummy\": missing required key \"dummy\""),
          "if/then with the condition in the message");
    Check(Has(Issues(schema, thing, R"({"type":"x","role":"door","dummy":"a"})"), "",
              "must not have \"dummy\""),
          "else/not names the forbidden key");
    Check(Has(Issues(schema, thing, R"({"type":"x","map":{"long":1}})"), "map.long", "at most 3"),
          "propertyNames");
    const auto closed = Issues(schema, "#/$defs/closed", R"({"a":true,"b":1})");
    Check(closed.size() == 1 && closed[0].kind == SchemaIssue::Kind::kUnknownKey,
          "additionalProperties false" + Dump(closed));
    Check(!Issues(schema, "#/$defs/missing", "{}").empty(), "an unknown pointer is an issue");
}

void TestText() {
    Check(validate::ClosestName("chasis", {"chassis", "wheel"}) == "chassis", "typo suggestion");
    Check(validate::ClosestName("xyz", {"chassis", "wheel"}).empty(), "no far suggestion");
    Check(validate::JsonEquals(Parse("[1,{\"a\":2}]"), Parse("[1.0,{\"a\":2}]")),
          "numbers compare by value");
    Check(!validate::JsonEquals(Parse("{\"a\":1}"), Parse("{\"a\":1,\"b\":2}")),
          "objects with other keys differ");
}

const char kVehicle[] = R"({
  "vehicleType": "automobile", "gameName": "TESTCAR",
  "vehicleClass": "executive", "frequency": 1, "basedOn": "vehicles/infernus",
  "colors": [[1, 1]],
  "handling": {"legacyName":"INFERNUS","mass":1400,"turnMass":2725.3,"dragMultiplier":1.5,
    "centreOfMass":[0,0,-0.25],"percentSubmerged":70,"tractionMultiplier":0.7,
    "tractionLoss":0.8,"tractionBias":0.5,"transmission":{"gears":5,"maxVelocity":240,
    "engineAcceleration":30,"engineInertia":10,"driveType":"fourWheel","engineType":"petrol"},
    "brakeDeceleration":11,"brakeBias":0.51,"abs":false,"steeringLock":30,
    "suspension":{"forceLevel":1.2,"dampingLevel":0.19,"highSpeedComDamp":0,"upperLimit":0.25,
    "lowerLimit":-0.1,"frontRearBias":0.5,"antiDiveMultiplier":0.4},"seatOffsetDistance":0.37,
    "collisionDamageMultiplier":0.72,"monetaryValue":95000,"frontLights":"small",
    "rearLights":"small","animGroup":1}
})";

void TestHandlingGroups(const validate::Schemas& schemas) {
    const char* partial = R"({"vehicleType":"automobile",
        "gameName":"TESTCAR","vehicleClass":"executive","frequency":1,%s
        "handling":{%s"mass":1500,"transmission":{"maxVelocity":250}}})";
    char text[512];
    const auto vehicle = [&schemas, &text] {
        return Issues(schemas.extras, "#/$defs/vehicle", text);
    };
    // Whether a group is complete is the registry's check (format.md 7.7);
    // the schema checks each key.
    std::snprintf(text, sizeof(text), partial, "", "\"legacyName\":\"INFERNUS\",");
    Check(vehicle().empty(),
          "a partial car group over a legacyName line passes the schema" + Dump(vehicle()));
    std::snprintf(text, sizeof(text), partial, "\"basedOn\":\"vehicles/infernus\",", "");
    Check(vehicle().empty(), "a partial car group over basedOn passes the schema");
    std::snprintf(text, sizeof(text), partial, "", "");
    const auto lineless = vehicle();
    Check(Has(lineless, "", "matches none of the allowed forms"),
          "a vehicle without legacyName or basedOn names no handling line" + Dump(lineless));
    std::snprintf(text, sizeof(text), partial, "", "\"legacyName\":\"ABCDEFGHIJKLMN\",");
    Check(Has(vehicle(), "handling.legacyName", "at most 13"),
          "legacyName holds 13 characters");
    std::snprintf(text, sizeof(text), partial, "\"basedOn\":\"mod.v2/infernus\",", "");
    Check(vehicle().empty(), "a path segment may contain a dot");
    std::snprintf(text, sizeof(text), partial, "\"basedOn\":\"vehicles/../infernus\",", "");
    Check(!vehicle().empty(), "a .. segment is rejected");
}

// The root data of an asset type (format.md 4): the asset keys and the
// node keys of a root.
void TestRootData(const validate::Schemas& schemas) {
    Check(Issues(schemas.extras, "#/$defs/vehicle", kVehicle).empty(),
          "a complete vehicle passes" + Dump(Issues(schemas.extras, "#/$defs/vehicle", kVehicle)));
    const auto wrong = Issues(schemas.extras, "#/$defs/object",
                              R"({"drawDistance":100,"flags":["damagable"],"colour":1})");
    Check(Has(wrong, "flags[0]", "did you mean \"damageable\"") && Has(wrong, "colour", "unknown"),
          "object data issues" + Dump(wrong));
    Check(Issues(schemas.extras, "#/$defs/object",
                 R"({"role":"root","drawDistance":50,"collisionBounds":{"min":[0,0,0],)"
                 R"("max":[1,1,1],"center":[0,0,0],"radius":1}})")
              .empty(),
          "the root's node keys sit beside the asset data");
    Check(Issues(schemas.extras, "#/$defs/object",
                 R"({"drawDistance":50,"textures":{"icon":{"compression":"none"}}})")
              .empty(),
          "settings of an image no material samples on an object");
    // The type comes from the folder, the model is the glb, and lod is the
    // node key (vlo) that the root's subtree inherits.
    for (const char* gone : {"type", "formatVersion", "model", "modelName", "lod"}) {
        const std::string text = std::string(R"({"drawDistance":50,")") + gone + R"(":"x"})";
        Check(Has(Issues(schemas.extras, "#/$defs/object", text), gone, ""),
              std::string(gone) + " is no key of the root data");
    }
    Check(Issues(schemas.extras, "#/$defs/object",
                 R"({"drawDistance":50,"lodModel":"objects/x/y"})")
              .empty(),
          "the LOD model of an object is lodModel");
    Check(Has(Issues(schemas.extras, "#/$defs/node", R"({"drawDistance":50})"), "drawDistance",
              "unknown"),
          "asset keys belong on the root only");
    Check(Issues(schemas.extras, "#/$defs/object",
                 R"x({"drawDistance":50,"basedOn":"objects/my area/CJ_FIREBIN_(L0)"})x")
              .empty(),
          "paths hold spaces, + and parentheses");
    Check(Has(Issues(schemas.extras, "#/$defs/object",
                     R"({"drawDistance":50,"basedOn":"objects/a,b"})"),
              "basedOn", "pattern") &&
              Has(Issues(schemas.extras, "#/$defs/object",
                         R"({"drawDistance":50,"basedOn":"objects/a. /b"})"),
                  "basedOn", "pattern"),
          "a comma or a segment ending in a space or a dot is no path");
    Check(Issues(schemas.extras, "#/$defs/animatedObject",
                 R"({"drawDistance":2.5,"animationBlock":null,"flags":["drawLast"],)"
                 R"("legacyFlags":32})")
              .empty(),
          "a draw distance below 4 and legacyFlags on an animated object");
    Check(Issues(schemas.extras, "#/$defs/animationLibrary",
                 R"({"role":"root","floatKeys":true,"cutscene":true})")
                  .empty() &&
              !Issues(schemas.extras, "#/$defs/node", R"({"floatKeys":true})").empty() &&
              !Issues(schemas.extras, "#/$defs/vehicle", R"({"floatKeys":true})").empty(),
          "floatKeys on the root of an animation library only");
    Check(Has(Issues(schemas.extras, "#/$defs/ped", R"({"loadedByName":true,"legacyId":5})"), "",
              "must not have"),
          "a ped loaded by name has no ID");
}

void TestUpgradeData(const validate::Schemas& schemas) {
    const auto part = Issues(schemas.extras, "#/$defs/upgrade",
                             R"({"legacyId":1025,"textureDictionary":"vehicle",)"
                             R"("drawDistance":100,"slot":"wheel",)"
                             R"("wheelSets":[{"set":0,"position":9},{"set":1}],)"
                             R"("shop":{"price":1000,"garages":["transfender"],)"
                             R"("nameTag":"GENWH6"}})");
    Check(part.empty(), "an upgrade part passes" + Dump(part));
    const auto spoiler = Issues(schemas.extras, "#/$defs/upgrade",
                                R"({"drawDistance":100,"slot":"spoiler",)"
                                R"("vehicles":["vehicles/elegy"],"wheelSets":[{"set":0}],)"
                                R"("shop":{"price":10,"garages":["garage"],"name":"Wing"}})");
    Check(Has(spoiler, "", "must not have \"wheelSets\"") &&
              Has(spoiler, "shop.garages[0]", "not an allowed value"),
          "wheel sets only on wheels, garages by name" + Dump(spoiler));
    Check(Has(Issues(schemas.extras, "#/$defs/upgrade", R"({"drawDistance":100})"), "",
              "missing required key \"slot\""),
          "an upgrade part needs a slot");
}

void TestUvInterpolation(const validate::Schemas& schemas) {
    Check(Issues(schemas.extras, "#/$defs/uvAnimation",
                 R"({"name":"matrix","interpolation":"linear"})").empty(),
          "linear UV interpolation is explicit");
    Check(Issues(schemas.extras, "#/$defs/uvAnimation",
                 R"({"name":"parameters","interpolation":"parameter"})").empty(),
          "parameter UV interpolation is explicit");
    Check(!Issues(schemas.extras, "#/$defs/uvAnimation",
                  R"({"name":"bad","interpolation":"cubic"})").empty(),
          "unknown UV interpolation is rejected");
}

void TestEmbeddedSchemas() {
    validate::Schemas schemas;
    std::string error;
    Check(validate::LoadSchemas(schemas, error), "embedded schema loads: " + error);
    TestRootData(schemas);
    TestUvInterpolation(schemas);
    const auto dummy = Issues(schemas.extras, "#/$defs/node", R"({"role":"dummy"})");
    Check(Has(dummy, "", "missing required key \"dummy\""), "dummy role needs dummy" +
                                                                Dump(dummy));
    Check(Has(Issues(schemas.extras, "#/$defs/node", R"({"collisionBounds":)"
                                                         R"({"min":[0,0,0],"max":[1,1,1],)"
                                                         R"("center":[0,0,0],"radius":1}})"),
              "", "must not have \"collisionBounds\""),
          "collisionBounds only on the root");
    Check(Issues(schemas.extras, "#/$defs/material",
                 R"({"paint":"primary","envMap":{"mode":"wave"},
                     "textureHints":{"baseColor":{"compression":"bc1","mipmaps":false}}})")
              .empty(),
          "a vehicle paint material passes");
    Check(Has(Issues(schemas.extras, "#/$defs/material", R"({"surface":"CAR","paint":"primary"})"),
              "", "must not have"),
          "a collision material cannot carry paint");
    Check(Issues(schemas.extras, "#/$defs/node",
                 R"({"collision":{"shape":"sphere","radius":0.5,"surface":"CAR"}})")
              .empty(),
          "a collision sphere passes");
    Check(Has(Issues(schemas.extras, "#/$defs/node", R"({"collision":{"shape":"sphere"}})"),
              "collision", "missing required key \"radius\""),
          "a sphere needs a radius");
    TestHandlingGroups(schemas);
    TestUpgradeData(schemas);
    Check(Issues(schemas.extras, "#/$defs/animation", R"({"compressed":false})").empty() &&
              Issues(schemas.extras, "#/$defs/animationSampler", R"({"start":0.5,
                  "storedTimes":[[1,0.5]],"storedValues":[[2,0,"0x7FC00000",0,1]]})")
                  .empty(),
          "animation extras");
    Check(!Issues(schemas.extras, "#/$defs/animationSampler",
                  R"({"storedValues":[[2,"nan",0,0,1]]})")
               .empty(),
          "a stored float is a number or 0x and eight hex digits");
    Check(Issues(schemas.extras, "#/$defs/material",
                 R"({"textureHints":{"normal":{"compression":"bc3"},"emissive":{}}})")
              .empty(),
          "pbr texture hint slots");
    const auto kept = Issues(schemas.extras, "#/$defs/material",
                             R"({"paint":"primary","legacyColor":[60,255,0],)"
                             R"("specular":{"factor":0},"bumpMap":{"coefficient":1},)"
                             R"("envMap":{"mode":"camera","texture":"missingname"},)"
                             R"("uvAnimations":[{"name":"a","slot":3,"keys":[)"
                             R"({"time":0,"uv":[1,0,0,1,0,0]},)"
                             R"({"time":1,"uv":[1,0,0,1,0,0]}]}],)"
                             R"("textureHints":{"bumpMap":{"filterMode":0,"addressU":4}}})");
    Check(kept.empty(), "kept vanilla material data passes" + Dump(kept));
    Check(Has(Issues(schemas.extras, "#/$defs/material",
                     R"({"dualTexture":{"sourceBlend":5,"destinationBlend":6},)"
                     R"("envMap":{"mode":"wave"}})"),
              "", "must not have"),
          "the dual texture combines with no other MatFX effect");
    Check(Issues(schemas.extras, "#/$defs/textureSet",
                 R"({"type":"textureSet","legacyTxd":"models/hud.txd","defaults":{"filter":2,)"
                 R"("wrapU":"border","wrapV":"none"}})")
              .empty(),
          "texture settings take RW numbers, none and border");
}

std::string ResourceText(int id) {
    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    HGLOBAL loaded = resource ? LoadResource(nullptr, resource) : nullptr;
    const char* bytes = loaded ? static_cast<const char*>(LockResource(loaded)) : nullptr;
    return bytes ? std::string(bytes, SizeofResource(nullptr, resource)) : std::string();
}

// The Blender add-on reads its enums from its own copy of the schema.
void TestAddonSchemaCopy() {
    const std::string converter = ResourceText(IDR_EXTRAS_SCHEMA);
    Check(!converter.empty() && converter == ResourceText(IDR_ADDON_EXTRAS_SCHEMA),
          "extras\\blender\\resource_system\\gtasa-extras.schema.json equals the converter's");
}

}  // namespace

void RunSchemaTests() {
    std::printf("schema\n");
    TestKeywords();
    TestText();
    TestEmbeddedSchemas();
    TestAddonSchemaCopy();
}

}  // namespace tests
