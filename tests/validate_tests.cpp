#include "validate_tests.h"

#include "clothes_tests.h"
#include "converter/validate/report.h"
#include "converter/validate/schemas.h"
#include "converter/validate/validate_input.h"
#include "converter/validate/validation.h"
#include "model/gltf_document.h"
#include "object/object_tree.h"
#include "test_support.h"
#include "texture/cache_key.h"
#include "texture_tests.h"

#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace tests {
namespace {

using validate::Severity;

// Three positions, a u16 index list and u8 colours of one triangle.
std::string Binary() {
    const float positions[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    const uint16_t indices[4] = {0, 1, 2, 0};
    const uint8_t colours[12] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255};
    std::string bin(reinterpret_cast<const char*>(positions), sizeof(positions));
    bin.append(reinterpret_cast<const char*>(indices), sizeof(indices));
    bin.append(reinterpret_cast<const char*>(colours), sizeof(colours));
    return bin;
}

const char kGlbTail[] = R"(
  "accessors": [
    {"bufferView":0,"componentType":5126,"type":"VEC3","count":3,"min":[0,0,0],"max":[1,1,0]},
    {"bufferView":1,"componentType":5123,"type":"SCALAR","count":3},
    {"bufferView":2,"componentType":5121,"normalized":true,"type":"VEC4","count":3}],
  "bufferViews": [{"buffer":0,"byteOffset":0,"byteLength":36},
    {"buffer":0,"byteOffset":36,"byteLength":6},{"buffer":0,"byteOffset":44,"byteLength":12}],
  "buffers": [{"byteLength":56}],
  "meshes": [
    {"name":"tri","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]},
    {"name":"tri_u8","primitives":[{"attributes":{"POSITION":0,"COLOR_0":2},"indices":1,
     "material":0}]},
    {"name":"col","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":1}]},
    {"name":"col_bad","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],
  "materials": [{"name":"body"},{"name":"collision","extras":{"gtasa":{"surface":"CAR"}}}],
  "scene": 0)";

// A glb whose node 0 is the root (with the given extras) and parent of the
// other nodes.
std::string Glb(const std::string& rootExtras, const std::vector<std::string>& nodes,
                const std::string& extra = std::string()) {
    std::string children;
    std::string list;
    for (size_t i = 0; i < nodes.size(); ++i) {
        children += (i == 0 ? "" : ",") + std::to_string(i + 1);
        list += "," + nodes[i];
    }
    const std::string json = R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],)"
                             R"("nodes":[{"name":"model","children":[)" +
                             children + R"(],"extras":{"gtasa":)" + rootExtras + "}}" + list +
                             "]," + extra + kGlbTail + "}";
    return MakeGlb(json, Binary());
}

const char kRoot[] = R"({"role":"root","formatVersion":1})";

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

const char kCarManifest[] = R"({
  "formatVersion": 1, "type": "vehicle", "vehicleType": "automobile", "gameName": "TESTCAR",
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

const char kObjectManifest[] = R"({"formatVersion":1,"type":"object","drawDistance":100})";

const char kPedManifest[] = R"({"formatVersion":1,"type":"ped","pedType":"CIVMALE",
  "statType":"STAT_SENSIBLE_GUY","animGroup":"man","radio":["kRose","sfUr"],
  "voice":{"type":"PED_TYPE_GEN","min":"VOICE_GEN_MALE01","max":"VOICE_GEN_MALE01"}})";

// Writes <mod>\<path>\asset.json and <path>\<name>.glb.
void WriteAsset(const std::wstring& mod, const std::string& path, const std::string& manifest,
                const std::string& glb) {
    std::wstring directory = mod + L"\\" + std::wstring(path.begin(), path.end());
    for (wchar_t& c : directory) {
        c = c == L'/' ? L'\\' : c;
    }
    const std::string name = path.substr(path.find_last_of('/') + 1);
    WriteFile(directory + L"\\asset.json", manifest);
    if (!glb.empty()) {
        WriteFile(directory + L"\\" + std::wstring(name.begin(), name.end()) + L".glb", glb);
    }
}

struct Result {
    validate::Report report;
    size_t assets = 0;
    std::string error;

    bool Has(Severity severity, const std::string& text) const {
        for (const validate::Diagnostic& d : report.Diagnostics()) {
            if (d.severity == severity &&
                (d.message.find(text) != std::string::npos ||
                 d.subject.find(text) != std::string::npos)) {
                return true;
            }
        }
        return false;
    }

    std::string Dump() const {
        std::string text;
        for (const validate::Diagnostic& d : report.Diagnostics()) {
            text += "\n    [" + d.asset + "] " + d.subject + ": " + d.message;
        }
        return text + "\n    " + error;
    }
};

void Run(const std::wstring& path, Result& result) {
    validate::Schemas schemas;
    validate::InputOptions options;
    options.path = path;
    validate::ValidationInput input;
    if (!validate::LoadSchemas(schemas, result.error) ||
        !validate::ResolveInput(options, input, result.error)) {
        return;
    }
    result.assets = validate::Validate(input, schemas, result.report);
    validate::ReleaseInput(input);
}

void TestValidVehicle() {
    const std::wstring mod = TemporaryDirectory(L"validate_valid");
    WriteAsset(mod, "vehicles/testcar", kCarManifest, Glb(kRoot, CarNodes()));
    Result result;
    Run(mod, result);
    Check(result.assets == 1 && result.report.Count(Severity::kError) == 0,
          "a complete vehicle validates without errors" + result.Dump());
    Check(!result.Has(Severity::kError, "is missing or invalid"),
          "a complete car group has no error" + result.Dump());

    const std::wstring partialMod = TemporaryDirectory(L"validate_partial");
    std::string partial = kCarManifest;
    const size_t mass = partial.find("\"turnMass\"");
    partial.erase(mass, partial.find("\"dragMultiplier\"") - mass);
    WriteAsset(partialMod, "vehicles/testcar", partial, Glb(kRoot, CarNodes()));
    Result partialResult;
    Run(partialMod, partialResult);
    Check(partialResult.Has(Severity::kError, "handling turnMass is missing or invalid"),
          "a partial car group rejects the vehicle" + partialResult.Dump());
}

void TestVehicleRules() {
    const std::wstring mod = TemporaryDirectory(L"validate_vehicle");
    std::vector<std::string> noWheel = CarNodes();
    noWheel.erase(noWheel.begin() + 4);
    WriteAsset(mod, "vehicles/nowheel", kCarManifest, Glb(kRoot, noWheel));
    std::vector<std::string> door = CarNodes();
    door.push_back(R"({"name":"door","extras":{"gtasa":{"role":"door","side":"lm"}}})");
    door.push_back(R"({"name":"door2","extras":{"gtasa":{"role":"door","side":"lx"}}})");
    WriteAsset(mod, "vehicles/doorcar", kCarManifest, Glb(kRoot, door));
    std::vector<std::string> noCollision = CarNodes();
    noCollision.pop_back();
    WriteAsset(mod, "vehicles/nocol", kCarManifest, Glb(kRoot, noCollision));
    std::vector<std::string> misread = CarNodes();
    misread.push_back(R"({"name":"windscreen_trim","mesh":0})");
    WriteAsset(mod, "vehicles/misread", kCarManifest, Glb(kRoot, misread));
    std::vector<std::string> longName = CarNodes();
    longName.push_back(R"({"name":"a_frame_name_of_24_chars"})");
    WriteAsset(mod, "vehicles/longname", kCarManifest, Glb(kRoot, longName));
    Result result;
    Run(mod, result);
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
    WriteAsset(mod, "objects/colours", kObjectManifest,
               Glb(kRoot, {R"({"name":"body","mesh":1})",
                           R"({"name":"colmesh","mesh":3,"extras":{"gtasa":{"collision":)"
                           R"({"shape":"mesh"}}}})"}));
    WriteAsset(mod, "objects/noroot", kObjectManifest,
               Glb(R"({"role":"chassis"})", {R"({"name":"body","mesh":0})"}));
    Result result;
    Run(mod, result);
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
    WriteAsset(mod, "objects/covered", kObjectManifest,
               Glb(kRoot, {R"({"name":"body","mesh":0})",
                           R"({"name":"colmesh","mesh":2,"extras":{"gtasa":{"collision":)"
                           R"({"shape":"mesh","faceOrder":[[0,1]]}}}})"}));
    WriteAsset(mod, "objects/misordered", kObjectManifest,
               Glb(kRoot, {R"({"name":"body","mesh":0})",
                           R"({"name":"colmesh","mesh":2,"extras":{"gtasa":{"collision":)"
                           R"({"shape":"mesh","faceOrder":[[0,2]]}}}})"}));
    Result result;
    Run(mod, result);
    Check(!result.Has(Severity::kError, "covered.glb"),
          "a faceOrder that covers the mesh passes" + result.Dump());
    Check(result.Has(Severity::kError, "the loader rejects the collision: faceOrder"),
          "a faceOrder that does not cover the mesh" + result.Dump());
}

void TestManifestAndNames() {
    const std::wstring mod = TemporaryDirectory(L"validate_manifest");
    WriteAsset(mod, "objects/broken", "{\n  \"formatVersion\": 1,\n  \"type\": \"object\"\n  x\n}",
               Glb(kRoot, {}));
    WriteAsset(mod, "objects/a_name_longer_than_23_chars", kObjectManifest, Glb(kRoot, {}));
    Result result;
    Run(mod, result);
    Check(result.Has(Severity::kError, "invalid JSON at line 4"), "JSON syntax with the line" +
                                                                     result.Dump());
    Check(result.Has(Severity::kError, "longer than 21 characters"),
          "the registry's name limit for world objects" + result.Dump());
}

void TestPedAndTextures() {
    const std::wstring mod = TemporaryDirectory(L"validate_ped");
    WriteAsset(mod, "peds/testped", kPedManifest,
               Glb(kRoot, {R"({"name":"hip","extras":{"gtasa":{"boneId":1}}})",
                           R"({"name":"odd","extras":{"gtasa":{"boneId":9}}})"}));
    const std::string image = R"("images":[{"uri":"../../../../outside.png"}],)"
                              R"("textures":[{"source":0}],)";
    WriteAsset(mod, "objects/uri", kObjectManifest, Glb(kRoot, {}, image));
    Result result;
    Run(mod, result);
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
    WriteZip(zip,
             {{"carmod/vehicles/testcar/asset.json", kCarManifest},
              {"carmod/vehicles/testcar/testcar.glb", glb}},
             6);
    Result zipped;
    Run(zip, zipped);
    Check(zipped.assets == 1 && zipped.report.Count(Severity::kError) == 0,
          "a zip whose root holds one folder" + zipped.Dump());

    const std::wstring loose = TemporaryDirectory(L"validate_loose");
    WriteFile(loose + L"\\thing.glb", Glb(kRoot, {R"({"name":"body","mesh":1})"}));
    Result single;
    Run(loose + L"\\thing.glb", single);
    Check(single.Has(Severity::kWarning, "no asset.json next to the glb") &&
              single.Has(Severity::kError, "COLOR_0 is stored as 8-bit"),
          "a glb on its own" + single.Dump());

    const std::wstring asset = TemporaryDirectory(L"validate_asset");
    WriteAsset(asset, "vehicles/testcar", kCarManifest, Glb(kRoot, CarNodes()));
    WriteAsset(asset, "vehicles/other", "{}", "");
    Result one;
    Run(asset + L"\\vehicles\\testcar", one);
    Check(one.assets == 1 && one.report.Count(Severity::kError) == 0,
          "one asset folder is checked alone" + one.Dump());
}

void TestClothing() {
    const std::wstring good = TemporaryDirectory(L"validate_clothing");
    WriteAsset(good, "clothes/models/testhat",
               R"({"formatVersion":1,"type":"clothing","clothes":{"parts":["hat"]}})",
               ClothesItemGlb("ripped", 6));
    Result valid;
    Run(good, valid);
    Check(valid.assets == 1 && valid.report.Count(Severity::kError) == 0,
          "a clothing item with _VERTEX_ID copies" + valid.Dump());
    const std::wstring bad = TemporaryDirectory(L"validate_clothing_bad");
    WriteAsset(bad, "clothes/models/testhat", R"({"formatVersion":1,"type":"clothing"})",
               ClothesItemGlb("ripped", 8));
    WriteAsset(bad, "clothes/models/testcap",
               R"({"formatVersion":1,"type":"clothing","clothes":{"parts":["tail"]}})",
               ClothesItemGlb("ripped", 6));
    Result invalid;
    Run(bad, invalid);
    Check(invalid.Has(Severity::kError, "the loader rejects the item"),
          "clothing shapes with other triangles" + invalid.Dump());
    Check(invalid.Has(Severity::kError, "\"tail\" is not an allowed value"),
          "an unknown clothes part" + invalid.Dump());
}

// A root with one child "damaged" (state damaged, a mesh) whose child
// "inner" has a mesh and the given extras.
std::string DamagedTreeGlb(const std::string& innerExtras) {
    const std::string json =
        R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[)"
        R"({"name":"model","children":[1],"extras":{"gtasa":)" +
        std::string(kRoot) +
        R"(}},{"name":"damaged","mesh":0,"children":[2],"extras":{"gtasa":{"state":"damaged"}}},)"
        R"({"name":"inner","mesh":0)" +
        (innerExtras.empty() ? std::string() : R"(,"extras":{"gtasa":)" + innerExtras + "}") +
        "}]," + kGlbTail + "}";
    return MakeGlb(json, Binary());
}

// format.md 5.3: the nearest node that sets state decides, so state ok below
// a damaged node puts the mesh back into the model's atomic.
void TestDamagedState() {
    const std::wstring root = TemporaryDirectory(L"validate_state");
    const std::wstring path = root + L"\\tree.glb";
    WriteFile(path, DamagedTreeGlb(R"({"state":"ok"})"));
    model::GltfDocument document;
    object::ObjectTree tree;
    std::string error;
    const bool built = document.Load(path, error) &&
                       object::BuildObjectTree(document, object::ModelKind::kAtomic, "tree",
                                               tree, error);
    std::map<std::string, int> owners;
    for (const object::MeshNode& mesh : tree.meshes) {
        owners[mesh.node->name] = mesh.owner;
    }
    Check(built && owners["damaged"] == 1 && owners["inner"] == 0,
          "an ok node below a damaged node belongs to the model's atomic: " + error);

    const char kDamageable[] =
        R"({"formatVersion":1,"type":"object","drawDistance":100,"flags":["damageable"]})";
    const std::wstring mod = TemporaryDirectory(L"validate_state_mod");
    WriteAsset(mod, "objects/okbelow", kDamageable, DamagedTreeGlb(R"({"state":"ok"})"));
    WriteAsset(mod, "objects/allbelow", kDamageable, DamagedTreeGlb(""));
    Result result;
    Run(mod, result);
    Check(!result.Has(Severity::kError, "okbelow") && !result.Has(Severity::kError, "damageable"),
          "state ok below a damaged node gives the model its mesh" + result.Dump());
    bool inherited = false;
    for (const validate::Diagnostic& d : result.report.Diagnostics()) {
        inherited = inherited || (d.severity == Severity::kError && d.asset == "objects/allbelow" &&
                                  d.message.find("no mesh without state damaged") !=
                                      std::string::npos);
    }
    Check(inherited, "a mesh below a damaged node without state of its own is damaged" +
                         result.Dump());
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
    WriteAsset(mod, "vehicles/scaled", kCarManifest, Glb(kRoot, car));
    WriteAsset(mod, "objects/shapes", kObjectManifest,
               Glb(kRoot, {R"({"name":"body","mesh":0})",
                           R"({"name":"oval","scale":[2,1,1],"extras":{"gtasa":{"collision":)"
                           R"({"shape":"sphere","radius":1}}}})",
                           R"({"name":"long","scale":[2,1,1],"extras":{"gtasa":{"collision":)"
                           R"({"shape":"box","size":[1,1,1]}}}})",
                           R"({"name":"askew","rotation":[0,0.3826834,0,0.9238795],)"
                           R"("extras":{"gtasa":{"collision":{"shape":"box","size":[1,1,1]}}}})"}));
    WriteAsset(mod, "objects/spinner",
               R"({"formatVersion":1,"type":"animatedObject","drawDistance":100,)"
               R"("animationBlock":"spinner"})",
               Glb(kRoot, {R"({"name":"blade","mesh":0,"scale":[1,3,1]})"}));
    Result result;
    Run(mod, result);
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

// A uri PNG with the DDS made from it, a loose PNG whose DDS was made from
// another PNG, and a DDS without a PNG.
void TestDdsFiles() {
    const std::wstring mod = TemporaryDirectory(L"validate_dds");
    const std::string image = R"("images":[{"uri":"skin.png"}],"textures":[{"source":0}],)";
    WriteAsset(mod, "objects/carried", kObjectManifest, Glb(kRoot, {}, image));
    const std::wstring directory = mod + L"\\objects\\carried";
    const std::string png = TestPng(8, 8);
    const std::string hash = texture::ContentHash(
        reinterpret_cast<const uint8_t*>(png.data()), png.size());
    WriteFile(directory + L"\\skin.png", png);
    WriteFile(directory + L"\\skin.dds", TestDds(8, 8, true, hash));
    WriteFile(directory + L"\\icon.png", TestPng(16, 16));
    WriteFile(directory + L"\\icon.dds", TestDds(16, 16, true, hash));
    WriteFile(directory + L"\\orphan.dds", TestDds(8, 8, true, hash));
    Result result;
    Run(mod, result);
    Check(result.Has(Severity::kInfo, "loads from its DDS") &&
              !result.Has(Severity::kWarning, "skin"),
          "a DDS made from its PNG is taken" + result.Dump());
    Check(result.Has(Severity::kWarning, "the DDS was not made from this PNG"),
          "a DDS of another PNG is reported" + result.Dump());
    Check(result.Has(Severity::kWarning, "a DDS is used only with its PNG"),
          "a DDS without its PNG is reported" + result.Dump());
}

// format.md 9.2 and 10: data the converter keeps from vanilla files loads.
// A damageable object without damaged meshes is a warning, a draw distance
// below 4 and unnamed flag bits are accepted, and road sign text past the
// four slots is reported.
void TestObjectData() {
    const char kManifest[] = R"({"formatVersion":1,"type":"object","drawDistance":2.5,
        "flags":["damageable"],"legacyFlags":16})";
    const std::wstring mod = TemporaryDirectory(L"validate_object_data");
    WriteAsset(mod, "objects/sign", kManifest,
               Glb(kRoot, {R"({"name":"board","mesh":0})",
                           R"({"name":"sign","extras":{"gtasa":{"effect":{"type":"roadsign",)"
                           R"("size":[1,1],"rotation":[0,0,0],"lines":["A","B","C"],)"
                           R"("hiddenLines":["D","E"],"legacyFlags":64}}}})"}));
    Result result;
    Run(mod, result);
    size_t errors = 0;
    for (const validate::Diagnostic& d : result.report.Diagnostics()) {
        errors += d.severity == Severity::kError ? 1 : 0;
    }
    Check(errors == 0, "kept vanilla object data loads" + result.Dump());
    Check(result.Has(Severity::kWarning, "no damaged version"),
          "damageable without a damaged mesh is a warning" + result.Dump());
    Check(result.Has(Severity::kWarning, "four slots keep the first four"),
          "road sign text past the fourth slot is reported" + result.Dump());
}

// format.md 9.2: no clump breaks, so a breakable node of a named clump or an
// IDE hier clump is reported.
void TestClumpBreakables() {
    const std::wstring mod = TemporaryDirectory(L"validate_clump_breakable");
    const std::vector<std::string> nodes = {
        R"({"name":"lid","mesh":0})",
        R"({"name":"glass","mesh":0,"extras":{"gtasa":{"role":"breakable"}}})"};
    WriteAsset(mod, "cutscene/models/box", R"({"formatVersion":1,"type":"clump",)"
                                           R"("loadedByName":true})",
               Glb(kRoot, nodes));
    WriteAsset(mod, "objects/crate", R"({"formatVersion":1,"type":"clump","drawDistance":100})",
               Glb(kRoot, nodes));
    Result result;
    Run(mod, result);
    size_t warnings = 0;
    for (const validate::Diagnostic& d : result.report.Diagnostics()) {
        warnings += d.severity == Severity::kWarning &&
                            d.message.find("role breakable is ignored") != std::string::npos
                        ? 1
                        : 0;
    }
    Check(warnings == 2, "a breakable node of a clump is reported" + result.Dump());
}

// format.md 12.4: the game compresses every clip of an ANPK package outside
// a cutscene, so compressed false next to floatKeys is reported.
void TestFloatKeysCompression() {
    const std::string json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[)"
        R"({"name":"lib","children":[1],)"
        R"("extras":{"gtasa":{"role":"root","formatVersion":1,"floatKeys":true}}},)"
        R"({"name":"Spine","extras":{"gtasa":{"boneId":3}}}],)"
        R"("buffers":[{"byteLength":20,"uri":"data:application/octet-stream;base64,)"
        R"(AAAAAAAAAAAAAAAAAAAAAAAAgD8="}],"bufferViews":[{"buffer":0,"byteLength":20}],)"
        R"("accessors":[{"bufferView":0,"componentType":5126,"count":1,"type":"SCALAR",)"
        R"("min":[0],"max":[0]},)"
        R"({"bufferView":0,"byteOffset":4,"componentType":5126,"count":1,"type":"VEC4"}],)"
        R"("animations":[{"name":"idle","extras":{"gtasa":{"compressed":false}},)"
        R"("samplers":[{"input":0,"output":1}],)"
        R"("channels":[{"sampler":0,"target":{"node":1,"path":"rotation"}}]}]})";
    const std::wstring mod = TemporaryDirectory(L"validate_float_keys");
    WriteAsset(mod, "anims/block", R"({"formatVersion":1,"type":"animationLibrary"})",
               MakeGlb(json));
    Result result;
    Run(mod, result);
    Check(result.Has(Severity::kWarning, "compressed false has no effect with floatKeys"),
          "compressed false in a library with floatKeys is reported" + result.Dump());
}

// A material list position past the primitives, two UV animations in a slot.
void TestSlots() {
    std::string json = std::string(R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],)") +
                       R"("nodes":[{"name":"model","children":[1],"extras":{"gtasa":)" + kRoot +
                       R"(}},{"name":"board","mesh":0}],)" + kGlbTail + "}";
    json.insert(json.find(R"("primitives")"), R"("extras":{"gtasa":{"materialSlots":[1]}},)");
    json.insert(json.find(R"("name":"body")") + 13,
                R"(,"extras":{"gtasa":{"uvAnimations":[{"name":"a","slot":2},)"
                R"({"name":"b","slot":2}]}})");
    const std::wstring mod = TemporaryDirectory(L"validate_slots");
    WriteAsset(mod, "objects/board", R"({"formatVersion":1,"type":"object"})",
               MakeGlb(json, Binary()));
    Result result;
    Run(mod, result);
    Check(result.Has(Severity::kError, "materialSlots does not give each") &&
              result.Has(Severity::kError, "share slot 2"),
          "a position past the primitives and a slot given twice are errors" + result.Dump());
}

}  // namespace

void RunValidateTests() {
    std::printf("validate\n");
    TestValidVehicle();
    TestVehicleRules();
    TestMeshAndCollision();
    TestWorldObjectCollision();
    TestManifestAndNames();
    TestPedAndTextures();
    TestInputs();
    TestClothing();
    TestDamagedState();
    TestFrameScale();
    TestDdsFiles();
    TestObjectData();
    TestClumpBreakables();
    TestFloatKeysCompression();
    TestSlots();
}

}  // namespace tests
