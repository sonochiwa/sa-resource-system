#include "validate_model_tests.h"

#include "model/gltf_document.h"
#include "object/object_tree.h"
#include "test_support.h"
#include "validate_support.h"

#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace tests {
namespace {

using validate::Severity;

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
    return MakeGlb(json, TriangleBinary());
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

    const char kDamageable[] = R"({"drawDistance":100,"flags":["damageable"]})";
    const std::wstring mod = TemporaryDirectory(L"validate_state_mod");
    WriteAsset(mod, "objects/okbelow", kDamageable, DamagedTreeGlb(R"({"state":"ok"})"));
    WriteAsset(mod, "objects/allbelow", kDamageable, DamagedTreeGlb(""));
    ValidationResult result;
    RunValidate(mod, result);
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

// format.md 9.2 and 10: data the converter keeps from vanilla files loads.
// A damageable object without damaged meshes is a warning, a draw distance
// below 4 and unnamed flag bits are accepted, and road sign text past the
// four slots is reported.
void TestObjectData() {
    const char kData[] = R"({"drawDistance":2.5,"flags":["damageable"],"legacyFlags":16})";
    const std::wstring mod = TemporaryDirectory(L"validate_object_data");
    WriteAsset(mod, "objects/sign", kData,
               Glb(kRoot, {R"({"name":"board","mesh":0})",
                           R"({"name":"sign","extras":{"gtasa":{"effect":{"type":"roadsign",)"
                           R"("size":[1,1],"rotation":[0,0,0],"lines":["A","B","C"],)"
                           R"("hiddenLines":["D","E"],"legacyFlags":64}}}})"}));
    ValidationResult result;
    RunValidate(mod, result);
    Check(result.report.Count(Severity::kError) == 0, "kept vanilla object data loads" +
                                                          result.Dump());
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
    WriteAsset(mod, "cutscene/models/box", R"({"loadedByName":true})", Glb(kRoot, nodes));
    WriteAsset(mod, "objects/crate", R"({"legacyId":19500})", Glb(kRoot, nodes));
    ValidationResult result;
    RunValidate(mod, result);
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
        R"("extras":{"gtasa":{"role":"root","floatKeys":true}}},)"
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
    WriteAsset(mod, "anims/block", "{}", MakeGlb(json));
    ValidationResult result;
    RunValidate(mod, result);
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
    WriteAsset(mod, "objects/board", kObjectData, MakeGlb(json, TriangleBinary()));
    ValidationResult result;
    RunValidate(mod, result);
    Check(result.Has(Severity::kError, "materialSlots does not give each") &&
              result.Has(Severity::kError, "share slot 2"),
          "a position past the primitives and a slot given twice are errors" + result.Dump());
}

void TestUnsafeUvPlayback() {
    const std::wstring mod = TemporaryDirectory(L"validate_uv_playback");
    const std::string key = R"({"time":0,"uv":[0,1,1,0,0,0]})";
    const std::string end = R"({"time":1,"uv":[0,1,1,0,0,0]})";
    const std::vector<std::string> entries = {
        R"({"name":"one","keys":[)" + key + "]}",
        R"({"name":"zero","duration":0,"keys":[)" + key + "," + end + "]}",
        R"({"name":"unordered","keys":[)" + key + "," + end + "," + key + "]}",
        R"({"name":"rounded","duration":1e-50,"keys":[)" + key + "," + end + "]}"};
    for (size_t i = 0; i < entries.size(); ++i) {
        std::string json = std::string(R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],)") +
                           R"("nodes":[{"name":"model","mesh":0}],)" + kGlbTail + "}";
        json.insert(json.find(R"("name":"body")") + 13,
                    R"(,"extras":{"gtasa":{"uvAnimations":[)" + entries[i] + "]}}");
        const std::string name = "objects/unsafe" + std::to_string(i);
        WriteAsset(mod, name, kObjectData, MakeGlb(json, TriangleBinary()));
        ValidationResult result;
        RunValidate(mod, result);
        Check(result.Has(Severity::kError, "UV animation"),
              "validate rejects unsafe UV playback " + std::to_string(i) + result.Dump());
    }
}

void TestLevelFileValidation() {
    const std::wstring mod = TemporaryDirectory(L"validate_level_file");
    WriteAsset(mod, "objects/own", kObjectData, Glb(kRoot, {}));
    WriteFile(mod + L"\\maps\\gta.dat", "IPL maps/missing.ipl\r\n");
    ValidationResult missing;
    RunValidate(mod, missing);
    Check(missing.Has(Severity::kWarning, "no layer provides"),
          "validate requests missing base context for level-file references" + missing.Dump());
    WriteFile(mod + L"\\maps\\gta.dat", "IPL " + std::string(62, 'x') + "\r\n");
    ValidationResult longName;
    RunValidate(mod, longName);
    Check(longName.Has(Severity::kError, "native filename buffer"),
          "validate rejects a physical level path over the native boundary" + longName.Dump());
    WriteFile(mod + L"\\maps\\own.ipl", "inst\r\nend\r\n");
    WriteFile(mod + L"\\maps\\gta.dat", "IPL maps/own.ipl\r\n");
    ValidationResult valid;
    RunValidate(mod, valid);
    Check(!valid.Has(Severity::kError, "level path"),
          "validate accepts a provided short logical level path" + valid.Dump());
}

}  // namespace

void RunValidateModelTests() {
    std::printf("validate models\n");
    TestDamagedState();
    TestObjectData();
    TestClumpBreakables();
    TestFloatKeysCompression();
    TestSlots();
    TestUnsafeUvPlayback();
    TestLevelFileValidation();
}

}  // namespace tests
