#include "frame_rule_tests.h"

#include "converter/convert/clump_atomics.h"
#include "cutscene/clump_plan.h"
#include "model/gltf_document.h"
#include "model/mesh_data.h"
#include "object/object_tree.h"
#include "test_support.h"
#include "vehicle/frame_names.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace tests {
namespace {

constexpr float kUv2[6] = {0.25f, 0.75f, 0.125f, 0.5f, 1.5f, 2.0f};

// One triangle: positions, u16 indices, three UV sets and an identity
// inverse bind matrix.
std::string Binary() {
    const float positions[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    const uint16_t indices[4] = {0, 1, 2, 0};
    const float uv0[6] = {0, 0, 1, 0, 0, 1};
    const float uv1[6] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    std::string bin(reinterpret_cast<const char*>(positions), sizeof(positions));
    bin.append(reinterpret_cast<const char*>(indices), sizeof(indices));
    bin.append(reinterpret_cast<const char*>(uv0), sizeof(uv0));
    bin.append(reinterpret_cast<const char*>(uv1), sizeof(uv1));
    bin.append(reinterpret_cast<const char*>(kUv2), sizeof(kUv2));
    bin.append(reinterpret_cast<const char*>(identity), sizeof(identity));
    return bin;
}

const char kTail[] = R"(
  "accessors": [
    {"bufferView":0,"componentType":5126,"type":"VEC3","count":3,"min":[0,0,0],"max":[1,1,0]},
    {"bufferView":1,"componentType":5123,"type":"SCALAR","count":3},
    {"bufferView":2,"componentType":5126,"type":"VEC2","count":3},
    {"bufferView":3,"componentType":5126,"type":"VEC2","count":3},
    {"bufferView":4,"componentType":5126,"type":"VEC2","count":3},
    {"bufferView":5,"componentType":5126,"type":"MAT4","count":1}],
  "bufferViews": [{"buffer":0,"byteOffset":0,"byteLength":36},
    {"buffer":0,"byteOffset":36,"byteLength":6},{"buffer":0,"byteOffset":44,"byteLength":24},
    {"buffer":0,"byteOffset":68,"byteLength":24},{"buffer":0,"byteOffset":92,"byteLength":24},
    {"buffer":0,"byteOffset":116,"byteLength":64}],
  "buffers": [{"byteLength":180}],
  "meshes": [
    {"name":"tri","primitives":[{"attributes":{"POSITION":0},"indices":1}]},
    {"name":"uvs","primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":2,"TEXCOORD_1":3,
     "TEXCOORD_2":4},"indices":1}]}],
  "scene": 0)";

// A root with a joint "bone" holding a mesh-only leaf, a mesh-only leaf
// "prop" and an empty node without GTA data; `extraName` names one more
// empty node below the root when not empty.
std::string ClumpGlb(const std::string& extraName) {
    const std::string extra =
        extraName.empty() ? std::string() : R"(,{"name":")" + extraName + R"("})";
    const std::string json =
        R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[)"
        R"({"name":"model","children":[1,3,4)" +
        std::string(extraName.empty() ? "" : ",5") +
        R"(],"extras":{"gtasa":{"role":"root","formatVersion":1}}},)"
        R"({"name":"bone","children":[2],"extras":{"gtasa":{"boneId":1}}},)"
        R"({"name":"bone_mesh","mesh":0},{"name":"prop","mesh":0},{"name":"empty"})" +
        extra + R"(],"skins":[{"joints":[1],"inverseBindMatrices":5}],)" + kTail + "}";
    return MakeGlb(json, Binary());
}

bool LoadGlb(const std::wstring& name, const std::string& glb, model::GltfDocument& document) {
    const std::wstring path = TemporaryDirectory(L"frame_rule") + L"\\" + name + L".glb";
    WriteFile(path, glb);
    std::string error;
    const bool loaded = document.Load(path, error);
    Check(loaded, "the frame test glb loads: " + error);
    return loaded;
}

const cgltf_node* NodeNamed(const model::GltfDocument& document, const std::string& name) {
    const cgltf_data& data = document.data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        if (data.nodes[i].name && name == data.nodes[i].name) {
            return &data.nodes[i];
        }
    }
    return nullptr;
}

// Clumps with a skeleton: every node is a frame except the mesh-only leaf
// below a joint, which is a mesh of the joint's frame (format.md 5.3).
void TestClumpFrames() {
    model::GltfDocument document;
    if (!LoadGlb(L"clump", ClumpGlb(""), document)) {
        return;
    }
    cutscene::ClumpPlan plan;
    std::string error;
    const bool planned = cutscene::PlanClump(document, plan, error);
    std::vector<std::string> names;
    for (const model::FrameSpec& frame : plan.frames) {
        names.push_back(frame.name);
    }
    Check(planned && names == std::vector<std::string>{"", "bone", "prop", "empty"},
          "a clump makes every node a frame but the mesh below a joint: " + error);
    bool boneMesh = false;
    bool propMesh = false;
    for (const cutscene::AtomicPlan& atomic : plan.atomics) {
        const std::string frame = plan.frames[static_cast<size_t>(atomic.frame)].name;
        boneMesh = boneMesh || (atomic.node == NodeNamed(document, "bone_mesh") && frame == "bone");
        propMesh = propMesh || (atomic.node == NodeNamed(document, "prop") && frame == "prop");
    }
    Check(boneMesh && propMesh, "a joint's mesh-only leaf hangs on the joint, prop on its own");

    model::GltfDocument longName;
    if (LoadGlb(L"clump_long", ClumpGlb("a_frame_name_of_24_chars"), longName)) {
        cutscene::ClumpPlan rejected;
        Check(!cutscene::PlanClump(longName, rejected, error) &&
                  error.find("23") != std::string::npos,
              "a clump frame name over 23 characters is an error: " + error);
    }
}

// A mesh-only leaf below a joint with extras.gtasa stays a frame; breakable
// and collision nodes are neither frames nor atomics (format.md 5.3, 9.2).
void TestClumpDataNodes() {
    const std::string json =
        R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[)"
        R"({"name":"model","children":[1,3,4],)"
        R"("extras":{"gtasa":{"role":"root","formatVersion":1}}},)"
        R"({"name":"bone","children":[2,5],"extras":{"gtasa":{"boneId":1}}},)"
        R"({"name":"kept","mesh":0,"extras":{"gtasa":{}}},)"
        R"({"name":"glass","mesh":0,"extras":{"gtasa":{"role":"breakable"}}},)"
        R"({"name":"hull","mesh":0,"extras":{"gtasa":{"collision":{"shape":"mesh"}}}},)"
        R"({"name":"bone_mesh","mesh":0}],)"
        R"("skins":[{"joints":[1],"inverseBindMatrices":5}],)" +
        std::string(kTail) + "}";
    model::GltfDocument document;
    if (!LoadGlb(L"clump_data", MakeGlb(json, Binary()), document)) {
        return;
    }
    cutscene::ClumpPlan plan;
    std::string error;
    const bool planned = cutscene::PlanClump(document, plan, error);
    std::vector<std::string> names;
    for (const model::FrameSpec& frame : plan.frames) {
        names.push_back(frame.name);
    }
    Check(planned && names == std::vector<std::string>{"", "bone", "kept"},
          "a leaf with extras.gtasa below a joint is a frame, data nodes are not: " + error);
    std::vector<std::string> atomics;
    for (const cutscene::AtomicPlan& atomic : plan.atomics) {
        atomics.push_back(atomic.node->name);
    }
    Check(atomics == std::vector<std::string>{"kept", "bone_mesh"},
          "breakable and collision meshes are no atomics of a clump");
    Check(plan.breakables == std::vector<const cgltf_node*>{NodeNamed(document, "glass")} &&
              plan.boneMeshes ==
                  std::vector<const cgltf_node*>{NodeNamed(document, "bone_mesh")},
          "the plan lists the ignored breakable node and the joint's mesh-only leaf");
}

// Clump objects and weapons: every node is a frame, its mesh the frame's
// atomic; atomic objects have no frame names to check.
void TestObjectFrames() {
    model::GltfDocument document;
    if (!LoadGlb(L"object", ClumpGlb(""), document)) {
        return;
    }
    object::ObjectTree tree;
    std::string error;
    const bool built =
        object::BuildObjectTree(document, object::ModelKind::kClump, "object", tree, error);
    Check(built && tree.frames.size() == 5 && tree.meshes.size() == 2,
          "every node of a clump object is a frame: " + error);
    model::GltfDocument longName;
    if (LoadGlb(L"object_long", ClumpGlb("a_frame_name_of_24_chars"), longName)) {
        object::ObjectTree clump;
        object::ObjectTree atomic;
        Check(!object::BuildObjectTree(longName, object::ModelKind::kClump, "object", clump,
                                       error) &&
                  error.find("24 characters") != std::string::npos,
              "an object frame name over 23 characters is an error: " + error);
        Check(object::BuildObjectTree(longName, object::ModelKind::kAtomic, "object", atomic,
                                      error),
              "an atomic object has no frame names to check: " + error);
    }
}

std::string Roleless(const char* name, const std::string& state, const std::string& lod,
                     bool alpha, vehicle::VehicleClass vehicleClass, bool& ok) {
    std::string result;
    std::string error;
    ok = vehicle::RolelessFrameName(name, state, lod, alpha, vehicleClass, result, error);
    return ok ? result : error;
}

// format.md 5.4: role-less vehicle names stay the node's own; "~" marks a
// name the engine would misread; the suffixes of state and lod are added
// unless the name already reads as them, and a name that reads as another
// state or lod fails, as does a long name.
void TestVehicleNames() {
    using vehicle::VehicleClass;
    constexpr VehicleClass kCar = VehicleClass::kAutomobile;
    bool ok = false;
    Check(Roleless("trim.001", "ok", "", false, kCar, ok) == "trim_ok" && ok,
          "a role-less name takes its state suffix");
    Check(Roleless("trim", "", "", true, kCar, ok) == "windscreen_trim" && ok,
          "renderPath alpha adds the windscreen prefix");
    Check(Roleless("windscreen_trim", "", "", false, kCar, ok) == "~windscreen_trim" && ok,
          "a windscreen name without renderPath alpha is kept apart");
    Check(Roleless("door_lf_dummy", "", "", false, kCar, ok) == "~door_lf_dummy" && ok,
          "a role-less node named like a part frame is kept apart");
    Check(Roleless("toprotor_cap", "", "", false, VehicleClass::kHeli, ok) == "toprotor_cap" &&
              ok,
          "no engine code reads rotor prefixes, so they stay as named");
    Roleless("lamp_dam", "", "", false, kCar, ok);
    Check(!ok, "a role-less name the engine reads as damaged needs state damaged");
    Check(Roleless("lamp_dam", "damaged", "", false, kCar, ok) == "lamp_dam" && ok,
          "a name that already reads as the node's state takes no suffix");
    Check(Roleless("boot_ok_dam", "damaged", "", false, kCar, ok) == "boot_ok_dam" && ok,
          "_dam wins over _ok, as in HideDamagedAtomicCB");
    Roleless("boot_ok", "damaged", "", false, kCar, ok);
    Check(!ok, "a name that reads as another state is an error");
    Check(Roleless("chassis_vlo2", "", "vlo", false, kCar, ok) == "chassis_vlo2" && ok,
          "_vlo anywhere in the name reads as the lod");
    Check(Roleless("trim_vlo", "ok", "vlo", false, kCar, ok) == "trim_vlo_ok" && ok,
          "only the suffix the name does not read as is added");
    Roleless("a_frame_name_of_24_chars", "", "", false, kCar, ok);
    Check(!ok, "a vehicle frame name over 23 characters is an error");
}

// The engine's reading of a frame name, and the node names the converter
// gives vanilla frames so that the loader writes the vanilla name back.
void TestVanillaFrameNames() {
    struct Case {
        const char* frame;
        const char* state;
        const char* lod;
        const char* node;
    };
    const Case cases[] = {
        {"door_lf_ok", "ok", "", "door_lf"},
        {"bonnet_dam_vlo", "damaged", "vlo", "bonnet"},
        {"chassis_vlo", "", "vlo", "chassis"},
        {"boot_ok_dam", "damaged", "", "boot_ok_dam"},
        {"ug_spoiler_dam01", "damaged", "", "ug_spoiler_dam01"},
        {"bonnet_ok ", "ok", "", "bonnet_ok "},
        {"chassis_vlo2", "", "vlo", "chassis_vlo2"},
        {"x_vlo_ok", "ok", "vlo", "x_vlo_ok"},
    };
    for (const Case& test : cases) {
        std::string state;
        std::string lod;
        vehicle::ReadStateAndLod(test.frame, state, lod);
        const std::string node = vehicle::VanillaNodeName(test.frame, state, lod);
        std::string written;
        std::string error;
        vehicle::RolelessFrameName(node.c_str(), state, lod, false,
                                   vehicle::VehicleClass::kAutomobile, written, error);
        Check(state == test.state && lod == test.lod && node == test.node &&
                  written == test.frame,
              std::string("vanilla frame '") + test.frame + "' reads as " + state + "/" + lod +
                  ", becomes node '" + node + "' and is written back as '" + written + "'");
    }
}

// One class table serves the converter and the loader: names compare as the
// engine's frame search does, case-insensitively.
void TestClassTables() {
    using vehicle::VehicleClass;
    VehicleClass vehicleClass = VehicleClass::kAutomobile;
    Check(vehicle::ClassFromIdeType("MTRUCK", vehicleClass) &&
              vehicleClass == VehicleClass::kMonsterTruck &&
              std::string(vehicle::ManifestName(vehicleClass)) == "monsterTruck",
          "the IDE type and the manifest name map to one class");
    const vehicle::PivotEntry* wheel =
        vehicle::FindPivotByFrame(VehicleClass::kAutomobile, "Wheel_RF_Dummy");
    Check(wheel != nullptr && wheel->mainWheel && std::string(wheel->meshFrame) == "wheel",
          "the main wheel is found by name in any case");
    const vehicle::PivotEntry* rear =
        vehicle::FindPivotByFrame(VehicleClass::kAutomobile, "wheel_rb_dummy");
    Check(rear != nullptr && rear->meshFrame == nullptr,
          "only the main wheel has a mesh frame of its own");
    Check(vehicle::IsTableName(VehicleClass::kAutomobile, "EXTRA3") &&
              !vehicle::IsTableName(VehicleClass::kTrain, "extra3"),
          "extras are table names only on classes with the extras block");
}
// The converter keeps every atomic of a clump frame (format.md 5.3).
void TestClumpAtomics() {
    convert::SourceModel model;
    model.frames.resize(3);
    model.frames[1].name = "lid";
    model.frames[2].name = "a_frame_name_of_23_char";
    model.geometries.resize(1);
    for (const int frame : {1, 1, 1, 2, 2}) {
        convert::SourceAtomic atomic;
        atomic.frame = frame;
        atomic.geometry = 0;
        model.atomics.push_back(atomic);
    }
    const std::vector<convert::AtomicNode> plain =
        convert::PlaceClumpAtomics(model, {false, false, false}, "box");
    Check(plain[0].onFrame && !plain[1].onFrame && plain[1].newFrame &&
              plain[1].name == "lid_mesh" && plain[2].name == "lid_mesh1" && plain[3].onFrame &&
              plain[4].name == "a_frame_name_of_23_mesh",
          "a frame's further atomics get child frames with names of 23 characters at most");
    const std::vector<convert::AtomicNode> joints =
        convert::PlaceClumpAtomics(model, {false, true, false}, "box");
    Check(!joints[0].onFrame && !joints[0].newFrame && joints[0].name == "lid_mesh" &&
              joints[1].name == "lid_mesh1" && !joints[1].newFrame,
          "a joint's atomics are mesh-only nodes below it");
}

// UV sets past the second reach the geometry (format.md 5.5).
void TestMoreUvSets() {
    model::GltfDocument document;
    if (!LoadGlb(L"uvs", ClumpGlb(""), document)) {
        return;
    }
    model::MeshData mesh;
    std::string error;
    const bool appended = model::AppendMesh(document, &document.data().meshes[1],
                                            model::Identity(), mesh, error);
    Check(appended && mesh.uv0.size() == 6 && mesh.uv1.size() == 6 && mesh.moreUvs.size() == 1 &&
              mesh.moreUvs[0] == std::vector<float>(kUv2, kUv2 + 6),
          "TEXCOORD_2 reaches the mesh: " + error);
}

}  // namespace

void RunFrameRuleTests() {
    std::printf("frames\n");
    TestClumpFrames();
    TestClumpDataNodes();
    TestObjectFrames();
    TestVehicleNames();
    TestVanillaFrameNames();
    TestClassTables();
    TestClumpAtomics();
    TestMoreUvSets();
}

}  // namespace tests
