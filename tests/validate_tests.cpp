#include "validate_tests.h"

#include "clothes_tests.h"
#include "test_support.h"
#include "texture/cache_key.h"
#include "texture_tests.h"
#include "validate_support.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace tests {
namespace {

using validate::Severity;

std::vector<std::string> CarNodes() {
    return {
        R"({"name":"chassis","mesh":0,"extras":{"gtasa":{"role":"chassis"}}})",
        R"({"name":"wheel_rf","mesh":0,"translation":[1,0,-1],)"
        R"("extras":{"gtasa":{"role":"wheel","side":"rf"}}})",
        R"({"name":"wheel_lf","translation":[-1,0,-1],)"
        R"("extras":{"gtasa":{"role":"wheel","side":"lf"}}})",
        R"({"name":"wheel_rr","translation":[1,0,1],)"
        R"("extras":{"gtasa":{"role":"wheel","side":"rr"}}})",
        R"({"name":"wheel_lr","translation":[-1,0,1],)"
        R"("extras":{"gtasa":{"role":"wheel","side":"lr"}}})",
        R"({"name":"sphere","extras":{"gtasa":{"collision":)"
        R"({"shape":"sphere","radius":1,"surface":"CAR"}}}})",
    };
}

const char kCarData[] = R"({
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

const char kPedData[] = R"({"pedType":"CIVMALE",
  "statType":"STAT_SENSIBLE_GUY","animGroup":"man","radio":["kRose","sfUr"],
  "voice":{"type":"PED_TYPE_GEN","min":"VOICE_GEN_MALE01","max":"VOICE_GEN_MALE01"}})";

void TestValidVehicle() {
    const std::wstring mod = TemporaryDirectory(L"validate_valid");
    WriteAsset(mod, "vehicles/testcar", kCarData, Glb(kRoot, CarNodes()));
    ValidationResult result;
    RunValidate(mod, result);
    Check(result.assets == 1 && result.report.Count(Severity::kError) == 0,
          "a complete vehicle validates without errors" + result.Dump());
    Check(!result.Has(Severity::kError, "is missing or invalid"),
          "a complete car group has no error" + result.Dump());

    const std::wstring partialMod = TemporaryDirectory(L"validate_partial");
    std::string partial = kCarData;
    const size_t mass = partial.find("\"turnMass\"");
    partial.erase(mass, partial.find("\"dragMultiplier\"") - mass);
    WriteAsset(partialMod, "vehicles/testcar", partial, Glb(kRoot, CarNodes()));
    ValidationResult partialResult;
    RunValidate(partialMod, partialResult);
    Check(partialResult.Has(Severity::kError, "handling turnMass is missing or invalid"),
          "a partial car group rejects the vehicle" + partialResult.Dump());
}

void TestVehicleRules() {
    const std::wstring mod = TemporaryDirectory(L"validate_vehicle");
    std::vector<std::string> noWheel = CarNodes();
    noWheel.erase(noWheel.begin() + 4);
    WriteAsset(mod, "vehicles/nowheel", kCarData, Glb(kRoot, noWheel));
    std::vector<std::string> door = CarNodes();
    door.push_back(R"({"name":"door","extras":{"gtasa":{"role":"door","side":"lm"}}})");
    door.push_back(R"({"name":"door2","extras":{"gtasa":{"role":"door","side":"lx"}}})");
    WriteAsset(mod, "vehicles/doorcar", kCarData, Glb(kRoot, door));
    std::vector<std::string> noCollision = CarNodes();
    noCollision.pop_back();
    WriteAsset(mod, "vehicles/nocol", kCarData, Glb(kRoot, noCollision));
    std::vector<std::string> misread = CarNodes();
    misread.push_back(R"({"name":"windscreen_trim","mesh":0})");
    WriteAsset(mod, "vehicles/misread", kCarData, Glb(kRoot, misread));
    std::vector<std::string> longName = CarNodes();
    longName.push_back(R"({"name":"a_frame_name_of_24_chars"})");
    WriteAsset(mod, "vehicles/longname", kCarData, Glb(kRoot, longName));
    ValidationResult result;
    RunValidate(mod, result);
    Check(result.Has(Severity::kWarning, "names this frame ~windscreen_trim"),
          "a role-less name the engine would misread is kept apart" + result.Dump());
    Check(result.Has(Severity::kError, "has 24 characters"),
          "a vehicle frame name over 23 characters" + result.Dump());
    Check(result.Has(Severity::kError, "without wheel lr"), "a missing wheel" + result.Dump());
    Check(result.Has(Severity::kError, "role door side lm is not in the automobile class table"),
          "a side the class table lacks" + result.Dump());
    Check(result.Has(Severity::kError, "\"lx\" is not an allowed value"),
          "a side outside the enum" + result.Dump());
    Check(result.Has(Severity::kError, "the vehicle has no collision"),
          "a vehicle without collision" + result.Dump());
}

void TestMeshAndCollision() {
    const std::wstring mod = TemporaryDirectory(L"validate_mesh");
    WriteAsset(mod, "objects/colours", kObjectData,
               Glb(kRoot, {R"({"name":"body","mesh":1})",
                           R"({"name":"colmesh","mesh":3,"extras":{"gtasa":{"collision":)"
                           R"({"shape":"mesh"}}}})"}));
    WriteAsset(mod, "objects/noroot", kObjectData,
               Glb(R"({"role":"chassis"})", {R"({"name":"body","mesh":0})"}));
    ValidationResult result;
    RunValidate(mod, result);
    Check(result.Has(Severity::kError, "COLOR_0 is stored as 8-bit"), "u8 colours" +
                                                                         result.Dump());
    Check(result.Has(Severity::kError, "has no collision material"),
          "a collision mesh with a render material" + result.Dump());
    Check(result.Has(Severity::kError, "no node has role root"), "a glb without root" +
                                                                    result.Dump());
}

// The loader's collision compiler runs on world objects: a faceOrder that
// does not cover the mesh is rejected as the game would reject it.
void TestWorldObjectCollision() {
    const std::wstring mod = TemporaryDirectory(L"validate_collision");
    WriteAsset(mod, "objects/covered", kObjectData,
               Glb(kRoot, {R"({"name":"body","mesh":0})",
                           R"({"name":"colmesh","mesh":2,"extras":{"gtasa":{"collision":)"
                           R"({"shape":"mesh","faceOrder":[[0,1]]}}}})"}));
    WriteAsset(mod, "objects/misordered", kObjectData,
               Glb(kRoot, {R"({"name":"body","mesh":0})",
                           R"({"name":"colmesh","mesh":2,"extras":{"gtasa":{"collision":)"
                           R"({"shape":"mesh","faceOrder":[[0,2]]}}}})"}));
    ValidationResult result;
    RunValidate(mod, result);
    Check(!result.Has(Severity::kError, "covered.glb"),
          "a faceOrder that covers the mesh passes" + result.Dump());
    Check(result.Has(Severity::kError, "the loader rejects the collision: faceOrder"),
          "a faceOrder that does not cover the mesh" + result.Dump());
}

// An asset is one glb (format.md 3); asset.json belongs to texture folders.
void TestLayoutAndNames() {
    const std::wstring mod = TemporaryDirectory(L"validate_layout");
    WriteFile(mod + L"\\ui\\broken\\asset.json", "{\n  \"type\": \"textureSet\"\n  x\n}");
    WriteFile(mod + L"\\objects\\area\\old\\asset.json", R"({"type":"object"})");
    WriteFile(mod + L"\\objects\\area\\old\\old.glb", Glb(kRoot, {}));
    WriteAsset(mod, "objects/a_name_longer_than_23_chars", kObjectData, Glb(kRoot, {}));
    WriteFile(mod + L"\\vehicles\\exported.glb",
              MakeGlb(R"({"asset":{"version":"2.0"},"nodes":[{"name":"car"}]})"));
    WriteAsset(mod, "objects/typo", R"({"drawDistanse":100})", Glb(kRoot, {}));
    ValidationResult result;
    RunValidate(mod, result);
    Check(result.Has(Severity::kError, "invalid JSON at line 3"), "JSON syntax with the line" +
                                                                     result.Dump());
    Check(result.Has(Severity::kError, "asset.json belongs only in texture folders"),
          "a folder with asset.json outside the texture folders" + result.Dump());
    Check(result.Has(Severity::kError, "longer than 21 characters"),
          "the registry's name limit for world objects" + result.Dump());
    Check(result.Has(Severity::kError, "so the glb carries no asset data"),
          "a glb exported without its root data" + result.Dump());
    Check(result.Has(Severity::kError, "drawDistanse"),
          "an unknown key of the asset data is an error" + result.Dump());
}

void TestPedAndTextures() {
    const std::wstring mod = TemporaryDirectory(L"validate_ped");
    WriteAsset(mod, "peds/testped", kPedData,
               Glb(kRoot, {R"({"name":"hip","extras":{"gtasa":{"boneId":1}}})",
                           R"({"name":"odd","extras":{"gtasa":{"boneId":9}}})"}));
    const std::string image = R"("images":[{"uri":"../../../../outside.png"}],)"
                              R"("textures":[{"source":0}],)";
    WriteAsset(mod, "objects/uri", kObjectData, Glb(kRoot, {}, image));
    ValidationResult result;
    RunValidate(mod, result);
    Check(result.Has(Severity::kError, "a ped needs a skinned mesh"), "ped mesh" + result.Dump());
    Check(result.Has(Severity::kError, "lacks bone IDs 0 Root"), "missing bones" + result.Dump());
    Check(result.Has(Severity::kError, "boneId 9 is not a bone of the ped skeleton"),
          "an animation-only bone on a ped" + result.Dump());
    Check(result.Has(Severity::kError, "leaves the content root"), "uri outside the root" +
                                                                      result.Dump());
}

void TestInputs() {
    const std::wstring folder = TemporaryDirectory(L"validate_zip_source");
    const std::string glb = Glb(kRoot, CarNodes());
    const std::wstring zip = folder + L"\\carmod.zip";
    WriteZip(zip, {{"carmod/vehicles/testcar.glb", WithData(glb, kCarData)}}, 6);
    ValidationResult zipped;
    RunValidate(zip, zipped);
    Check(zipped.assets == 1 && zipped.report.Count(Severity::kError) == 0,
          "a zip whose root holds one folder" + zipped.Dump());

    const std::wstring loose = TemporaryDirectory(L"validate_loose");
    WriteFile(loose + L"\\thing.glb", Glb(kRoot, {R"({"name":"body","mesh":1})"}));
    ValidationResult single;
    RunValidate(loose + L"\\thing.glb", single);
    Check(single.Has(Severity::kWarning, "the glb is in no category folder") &&
              single.Has(Severity::kError, "COLOR_0 is stored as 8-bit"),
          "a glb on its own" + single.Dump());

    const std::wstring asset = TemporaryDirectory(L"validate_asset");
    WriteAsset(asset, "vehicles/testcar", kCarData, Glb(kRoot, CarNodes()));
    WriteFile(asset + L"\\vehicles\\other.glb", "");
    ValidationResult one;
    RunValidate(asset + L"\\vehicles\\testcar.glb", one);
    Check(one.assets == 1 && one.report.Count(Severity::kError) == 0,
          "one asset glb is checked alone" + one.Dump());
}

void TestClothing() {
    const std::wstring good = TemporaryDirectory(L"validate_clothing");
    WriteAsset(good, "clothes/models/testhat",
               R"({"clothes":{"parts":["hat"]}})",
               ClothesItemGlb("ripped", 6));
    WriteFile(good + L"\\clothes\\textures\\player_torso\\torso.png", TestPng(8, 16));
    WriteFile(good + L"\\clothes\\textures\\player_torso\\torso_fat.png", TestPng(8, 16));
    ValidationResult valid;
    RunValidate(good, valid);
    Check(valid.assets == 1 && valid.report.Count(Severity::kError) == 0,
          "a clothing item with _VERTEX_ID copies" + valid.Dump());
    const std::wstring bad = TemporaryDirectory(L"validate_clothing_bad");
    WriteAsset(bad, "clothes/models/testhat", "{}",
               ClothesItemGlb("ripped", 8));
    WriteAsset(bad, "clothes/models/testcap",
               R"({"clothes":{"parts":["tail"]}})",
               ClothesItemGlb("ripped", 6));
    WriteFile(bad + L"\\clothes\\textures\\player_torso\\torso.png", TestPng(8, 16));
    WriteFile(bad + L"\\clothes\\textures\\player_torso\\torso_fat.png", TestPng(16, 16));
    ValidationResult invalid;
    RunValidate(bad, invalid);
    Check(invalid.Has(Severity::kError, "the loader rejects the item"),
          "clothing shapes with other triangles" + invalid.Dump());
    Check(invalid.Has(Severity::kError, "\"tail\" is not an allowed value"),
          "an unknown clothes part" + invalid.Dump());
    Check(invalid.Has(Severity::kError, "body texture variants must have matching dimensions"),
          "validate shares the loader's body canvas guard" + invalid.Dump());
}

// format.md 5.2 and 11: scale a frame cannot keep is reported where it goes,
// and collision shapes the engine cannot hold are errors.
void TestFrameScale() {
    const std::wstring mod = TemporaryDirectory(L"validate_scale");
    std::vector<std::string> car = CarNodes();
    car[0] = R"({"name":"chassis","mesh":0,"scale":[2,2,2],)"
             R"("extras":{"gtasa":{"role":"chassis"}}})";
    car.push_back(R"({"name":"door_ok","mesh":0,"translation":[1,0,0],)"
                  R"("extras":{"gtasa":{"role":"door","side":"lf","state":"ok"}}})");
    car.push_back(R"({"name":"door_dam","mesh":0,"translation":[1,0,0],"scale":[2,2,2],)"
                  R"("extras":{"gtasa":{"role":"door","side":"lf","state":"damaged"}}})");
    WriteAsset(mod, "vehicles/scaled", kCarData, Glb(kRoot, car));
    WriteAsset(mod, "objects/shapes", kObjectData,
               Glb(kRoot, {R"({"name":"body","mesh":0})",
                           R"({"name":"oval","scale":[2,1,1],"extras":{"gtasa":{"collision":)"
                           R"({"shape":"sphere","radius":1}}}})",
                           R"({"name":"long","scale":[2,1,1],"extras":{"gtasa":{"collision":)"
                           R"({"shape":"box","size":[1,1,1]}}}})",
                           R"({"name":"askew","rotation":[0,0.3826834,0,0.9238795],)"
                           R"("extras":{"gtasa":{"collision":{"shape":"box","size":[1,1,1]}}}})"}));
    WriteAsset(mod, "objects/spinner",
               R"({"drawDistance":100,)"
               R"("animationBlock":"spinner"})",
               Glb(kRoot, {R"({"name":"blade","mesh":0,"scale":[1,3,1]})"}));
    ValidationResult result;
    RunValidate(mod, result);
    Check(result.Has(Severity::kWarning, "vehicle part are baked into its meshes"),
          "a scaled vehicle part is reported" + result.Dump());
    Check(result.Has(Severity::kWarning, "onto the part frame") &&
              !result.Has(Severity::kWarning, "differs from the part's pivot"),
          "a scaled damaged door sits at its pivot; its scale goes into the mesh" +
              result.Dump());
    Check(result.Has(Severity::kError, "scaled differently along its axes") &&
              result.Has(Severity::kError, "turned off the model axes"),
          "uneven spheres and turned boxes are errors" + result.Dump());
    Check(!result.Has(Severity::kError, "\"long\""), "a box scaled along an axis is valid" +
                                                         result.Dump());
    Check(result.Has(Severity::kWarning, "every frame of an animated object"),
          "a scaled animated object frame is reported" + result.Dump());
}

// A uri PNG with the DDS made from it, and a texture folder with a PNG whose
// DDS was made from another PNG and a DDS without a PNG.
void TestDdsFiles() {
    const std::wstring mod = TemporaryDirectory(L"validate_dds");
    const std::string image =
        R"("images":[{"uri":"../textures/carried/skin.png"}],"textures":[{"source":0}],)";
    WriteAsset(mod, "objects/carried", kObjectData, Glb(kRoot, {}, image));
    const std::wstring textures = mod + L"\\textures\\carried";
    const std::wstring icons = mod + L"\\ui\\icons";
    const std::string png = TestPng(8, 8);
    const std::string hash = texture::ContentHash(
        reinterpret_cast<const uint8_t*>(png.data()), png.size());
    WriteFile(textures + L"\\skin.png", png);
    WriteFile(textures + L"\\skin.dds", TestDds(8, 8, true, hash));
    WriteFile(icons + L"\\asset.json", R"({"type":"textureSet"})");
    WriteFile(icons + L"\\icon.png", TestPng(16, 16));
    WriteFile(icons + L"\\icon.dds", TestDds(16, 16, false, hash));
    WriteFile(icons + L"\\orphan.dds", TestDds(8, 8, false, hash));
    ValidationResult result;
    RunValidate(mod, result);
    Check(result.Has(Severity::kInfo, "loads from its DDS") &&
              !result.Has(Severity::kWarning, "skin"),
          "a DDS made from its PNG is taken" + result.Dump());
    Check(result.Has(Severity::kWarning, "the DDS was not made from this PNG"),
          "a DDS of another PNG is reported" + result.Dump());
    Check(result.Has(Severity::kWarning, "a DDS is used only with its PNG"),
          "a DDS without its PNG is reported" + result.Dump());
}

}  // namespace

void RunValidateTests() {
    std::printf("validate\n");
    TestValidVehicle();
    TestVehicleRules();
    TestMeshAndCollision();
    TestWorldObjectCollision();
    TestLayoutAndNames();
    TestPedAndTextures();
    TestInputs();
    TestClothing();
    TestFrameScale();
    TestDdsFiles();
}

}  // namespace tests
