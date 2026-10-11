#include "frame_tests.h"

#include "clothes/clothes_plan.h"
#include "clothes_tests.h"
#include "collision/shape_placement.h"
#include "converter/convert/transform.h"
#include "cutscene/clump_plan.h"
#include "game/rw_types.h"
#include "model/gltf_document.h"
#include "model/rigid_frames.h"
#include "model/transform.h"
#include "object/object_tree.h"
#include "ped/ped_bones.h"
#include "ped/ped_skeleton.h"
#include "test_support.h"
#include "validate_support.h"
#include "vehicle/hierarchy_plan.h"
#include "vehicle/vehicle_tree.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace tests {
namespace {

constexpr float kQuarterTurn = 1.5707963f;
constexpr float kEighthTurn = 0.7853982f;

bool Near(float a, float b) {
    return std::fabs(a - b) < 1e-4f;
}

model::Mat4 Scale(float x, float y, float z) {
    model::Mat4 m = model::Identity();
    m.m[0] = x;
    m.m[5] = y;
    m.m[10] = z;
    return m;
}

// A turn about the z axis.
model::Mat4 TurnZ(float angle) {
    model::Mat4 m = model::Identity();
    m.m[0] = std::cos(angle);
    m.m[1] = std::sin(angle);
    m.m[4] = -std::sin(angle);
    m.m[5] = std::cos(angle);
    return m;
}

size_t CountReason(const std::vector<model::RigidNode>& rigid, model::RigidReason reason) {
    size_t count = 0;
    for (const model::RigidNode& entry : rigid) {
        count += entry.reason == reason ? 1 : 0;
    }
    return count;
}

bool Lists(const std::vector<model::RigidNode>& rigid, const char* name,
           model::RigidReason reason) {
    for (const model::RigidNode& entry : rigid) {
        if (entry.reason == reason && entry.node->name && std::string(entry.node->name) == name) {
            return true;
        }
    }
    return false;
}

// One triangle (positions, u16 indices) bound to joint 0 (JOINTS_0,
// WEIGHTS_0), then 32 identity matrices.
std::string Binary(float bindScale = 1.0f) {
    std::vector<float> floats = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    std::string bin(reinterpret_cast<const char*>(floats.data()), floats.size() * sizeof(float));
    const uint16_t indices[4] = {0, 1, 2, 0};
    bin.append(reinterpret_cast<const char*>(indices), sizeof(indices));
    bin.append(12, '\0');
    for (int v = 0; v < 3; ++v) {
        const float weights[4] = {1, 0, 0, 0};
        bin.append(reinterpret_cast<const char*>(weights), sizeof(weights));
    }
    for (size_t j = 0; j < ped::kStockBoneCount; ++j) {
        model::Mat4 identity = model::Identity();
        identity.m[0] = bindScale;
        bin.append(reinterpret_cast<const char*>(identity.m), sizeof(identity.m));
    }
    return bin;
}

// Mesh 0 is the triangle, mesh 1 the skinned triangle; accessor 4 holds the
// inverse bind matrices.
const char kTail[] =
    R"("accessors":[)"
    R"({"bufferView":0,"componentType":5126,"type":"VEC3","count":3,"min":[0,0,0],"max":[1,1,0]},)"
    R"({"bufferView":0,"byteOffset":36,"componentType":5123,"type":"SCALAR","count":3},)"
    R"({"bufferView":0,"byteOffset":44,"componentType":5121,"type":"VEC4","count":3},)"
    R"({"bufferView":0,"byteOffset":56,"componentType":5126,"type":"VEC4","count":3},)"
    R"({"bufferView":0,"byteOffset":104,"componentType":5126,"type":"MAT4","count":32}],)"
    R"("bufferViews":[{"buffer":0,"byteLength":2152}],"buffers":[{"byteLength":2152}],)"
    R"("meshes":[{"name":"tri","primitives":[{"attributes":{"POSITION":0},"indices":1}]},)"
    R"({"name":"skinned","primitives":[{"attributes":{"POSITION":0,"JOINTS_0":2,)"
    R"("WEIGHTS_0":3},"indices":1}]}])";

// A glb whose node 0 is the scene.
std::string SceneGlb(const std::string& nodes, const std::string& more = std::string(),
                     float bindScale = 1.0f) {
    return MakeGlb(R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[)" +
                       nodes + "]," + more + kTail + "}",
                   Binary(bindScale));
}

std::string Root(const std::string& children) {
    return R"({"name":"model","children":[)" + children +
           R"(],"extras":{"gtasa":{"role":"root"}}})";
}

bool Load(const wchar_t* name, const std::string& glb, model::GltfDocument& document) {
    const std::wstring path = TemporaryDirectory(name) + L"\\model.glb";
    WriteFile(path, glb);
    std::string error;
    const bool loaded = document.Load(path, error);
    Check(loaded, "the test glb loads: " + error);
    return loaded;
}

// RenderWare's stream reader sets the matrix type from the matrix itself.
void TestMatrixFlags() {
    const uint32_t orthonormal = game::kMatrixTypeNormal | game::kMatrixTypeOrthogonal;
    Check(model::StreamMatrixFlags(TurnZ(0.3f)) == orthonormal, "a rotation is orthonormal");
    Check(model::StreamMatrixFlags(Scale(-1, 1, 1)) == orthonormal,
          "a mirror has unit axes at right angles");
    Check(model::StreamMatrixFlags(Scale(2, 2, 2)) == game::kMatrixTypeOrthogonal,
          "a scaled matrix is orthogonal only");
    model::Mat4 shear = model::Identity();
    shear.m[4] = 0.6f;
    shear.m[5] = 0.8f;
    Check(model::StreamMatrixFlags(shear) == game::kMatrixTypeNormal,
          "a shear with unit axes is normal only");
    Check(model::IsRigid(TurnZ(0.3f)) && !model::IsRigid(Scale(1.01f, 1, 1)) &&
              !model::IsRigid(Scale(-1, 1, 1)) && model::IsRigid(Scale(1.0001f, 1, 1)),
          "rigid means a rotation within float noise, not mirrored");
}

// World objects: clump frames keep scale; animated objects bake it.
void TestObjectFrames() {
    model::GltfDocument document;
    const std::string glb = SceneGlb(
        Root("1") + R"(,{"name":"arm","translation":[1,0,0],"scale":[2,2,2],"mesh":0,)"
                    R"("children":[2]},{"name":"hand","translation":[1,0,0],"mesh":0})");
    object::ObjectTree tree;
    std::string error;
    if (!Load(L"frames_object", glb, document) ||
        !object::BuildObjectTree(document, object::ModelKind::kClump, "model", tree, error)) {
        Check(false, "object tree: " + error);
        return;
    }
    std::vector<model::FrameSpec> frames;
    std::vector<model::RigidNode> rigid;
    std::vector<model::Mat4> worlds =
        object::PlanClumpFrames(document, tree, false, frames, rigid);
    Check(frames.size() == 3 && Near(model::AxisLengths(frames[1].local).x, 2.0f) &&
              Near(frames[2].local.m[12], 1.0f) && rigid.empty(),
          "a clump frame keeps its node's scale; its child's local is its own");
    frames.clear();
    worlds = object::PlanClumpFrames(document, tree, true, frames, rigid);
    const model::Mat4 bake =
        model::Multiply(model::InverseAffine(worlds[2]), tree.meshes[1].world);
    Check(model::IsRigid(frames[1].local) && model::IsRigid(frames[2].local) &&
              Near(frames[2].local.m[12], 2.0f) && Near(model::AxisLengths(bake).x, 2.0f),
          "an animated object's frames keep position and rotation, the mesh the scale");
    Check(rigid.size() == 2 && Lists(rigid, "arm", model::RigidReason::kAnimatedObject),
          "the animated object's scaled nodes are reported");
}

// Named and cutscene clumps keep the whole frame matrix, mirroring included;
// a mesh node without a joint above it is a frame of its own (format.md 5.3).
void TestClumpFrames() {
    model::GltfDocument document;
    const std::string glb = SceneGlb(
        Root("1") + R"(,{"name":"prop","matrix":[-1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1],)"
                    R"("children":[2]},)"
                    R"({"name":"prop_mesh","translation":[0,0.5,0],"mesh":0})");
    cutscene::ClumpPlan plan;
    std::string error;
    if (!Load(L"frames_clump", glb, document) || !cutscene::PlanClump(document, plan, error)) {
        Check(false, "clump plan: " + error);
        return;
    }
    Check(plan.frames.size() == 3 && model::Determinant3(plan.frames[1].local) < 0.0f &&
              model::StreamMatrixFlags(plan.frames[1].local) ==
                  (game::kMatrixTypeNormal | game::kMatrixTypeOrthogonal),
          "a mirrored clump frame keeps its mirror");
    Check(plan.atomics.size() == 1 && plan.atomics[0].frame == 2 &&
              Near(plan.frames[2].local.m[14], 0.5f) && model::IsRigid(plan.atomics[0].bake) &&
              Near(plan.atomics[0].bake.m[14], 0.0f),
          "a mesh node's transform is its frame's, its mesh unbaked");
}

std::string CarGlb() {
    return SceneGlb(
        Root("1,2,3,4,5,6,8,9") +
        R"(,{"name":"chassis","mesh":0,"scale":[2,2,2],"extras":{"gtasa":{"role":"chassis"}}},)"
        R"({"name":"wheel_rf","mesh":0,"translation":[1,0,-1],)"
        R"("extras":{"gtasa":{"role":"wheel","side":"rf"}}},)"
        R"({"name":"wheel_lf","translation":[-1,0,-1],)"
        R"("extras":{"gtasa":{"role":"wheel","side":"lf"}}},)"
        R"({"name":"wheel_rr","translation":[1,0,1],)"
        R"("extras":{"gtasa":{"role":"wheel","side":"rr"}}},)"
        R"({"name":"wheel_lr","translation":[-1,0,1],)"
        R"("extras":{"gtasa":{"role":"wheel","side":"lr"}}},)"
        R"({"name":"door","translation":[1,0,0],"children":[7],)"
        R"("extras":{"gtasa":{"role":"door","side":"lf"}}},)"
        R"({"name":"panel","mesh":0,"scale":[3,3,3]},)"
        R"({"name":"fin","mesh":0,"scale":[1.5,1.5,1.5]},)"
        R"({"name":"mount","scale":[2,2,2],)"
        R"("extras":{"gtasa":{"role":"upgradeMount","upgradeSlot":"roof"}}})");
}

const model::FrameSpec* FindFrame(const vehicle::VehiclePlan& plan, const std::string& name) {
    for (const model::FrameSpec& frame : plan.frames) {
        if (frame.name == name) {
            return &frame;
        }
    }
    return nullptr;
}

// Vehicles: parts and mounts are rigid, collapsed members bake, other frames
// keep their scale.
void TestVehicleFrames() {
    model::GltfDocument document;
    vehicle::VehicleTree tree;
    vehicle::VehiclePlan plan;
    std::string error;
    if (!Load(L"frames_vehicle", CarGlb(), document) ||
        !vehicle::BuildVehicleTree(document, vehicle::VehicleClass::kAutomobile, tree, error) ||
        !vehicle::PlanVehicle(document, tree, vehicle::VehicleClass::kAutomobile, "car", plan,
                              error)) {
        Check(false, "vehicle plan: " + error);
        return;
    }
    const model::FrameSpec* chassis = FindFrame(plan, "chassis");
    const model::FrameSpec* fin = FindFrame(plan, "fin");
    const model::FrameSpec* mount = FindFrame(plan, "ug_roof");
    Check(chassis && model::IsRigid(chassis->local) && fin &&
              Near(model::AxisLengths(fin->local).x, 1.5f) && mount &&
              model::IsRigid(mount->local),
          "a part frame and a mount are rigid, a role-less frame keeps its scale");
    Check(Lists(plan.rigid, "chassis", model::RigidReason::kVehiclePart) &&
              Lists(plan.rigid, "panel", model::RigidReason::kCollapsedMember) &&
              Lists(plan.rigid, "mount", model::RigidReason::kUpgradeMount) &&
              plan.rigid.size() == 3,
          "the vehicle's baked and dropped scales are reported");
    bool bakedChassis = false;
    bool bakedPanel = false;
    for (const vehicle::AtomicPlan& atomic : plan.atomics) {
        for (const vehicle::MeshSource& source : atomic.sources) {
            const float length = model::AxisLengths(source.bake).x;
            bakedChassis = bakedChassis || (std::string(source.node->name) == "chassis" &&
                                            Near(length, 2.0f));
            bakedPanel = bakedPanel || (std::string(source.node->name) == "panel" &&
                                        Near(length, 3.0f));
        }
    }
    Check(bakedChassis && bakedPanel, "the part's and the member's scale go into the meshes");
}

// A ped of the 32 stock joints with a scaled spine.
std::string PedGlb(bool parts = false, bool reverse = false, bool differentBind = false) {
    std::string nodes = Root(parts ? "1,33,34" : "1,33");
    for (size_t bone = 0; bone < ped::kStockBoneCount; ++bone) {
        const int32_t id = ped::kStockBones[bone].boneId;
        std::string children;
        for (size_t child = 0; child < ped::kStockBoneCount; ++child) {
            if (ped::kStockBones[child].parentBoneId == id) {
                children += (children.empty() ? "" : ",") + std::to_string(child + 1);
            }
        }
        nodes += R"(,{"name":"b)" + std::to_string(id) + "\"" +
                 (id == 2 ? R"(,"scale":[1.5,1.5,1.5])" : "") +
                 (children.empty() ? "" : R"(,"children":[)" + children + "]") +
                 R"(,"extras":{"gtasa":{"boneId":)" + std::to_string(id) + "}}}";
    }
    nodes += R"(,{"name":"body","mesh":1,"skin":0})";
    if (parts) {
        nodes += R"(,{"name":"shirt","mesh":1,"skin":1})";
    }
    std::string joints;
    std::string other;
    for (size_t bone = 0; bone < ped::kStockBoneCount; ++bone) {
        joints += (bone == 0 ? "" : ",") + std::to_string(bone + 1);
        other += (bone == 0 ? "" : ",") +
                 std::to_string(reverse ? ped::kStockBoneCount - bone : bone + 1);
    }
    std::string skins = R"("skins":[{"joints":[)" + joints + R"(],"inverseBindMatrices":4})";
    if (parts) {
        skins += R"(,{"joints":[)" + other + "]" +
                 (differentBind ? "" : R"(,"inverseBindMatrices":4)") + "}";
    }
    return SceneGlb(nodes, skins + "],", differentBind ? 2.0f : 1.0f);
}

void TestPedParts() {
    model::GltfDocument document;
    ped::SkeletonPlan plan;
    model::MeshData mesh;
    std::string error;
    if (!Load(L"ped_parts", PedGlb(true, true), document) ||
        !ped::PlanSkeleton(document, "ped", plan, error) ||
        !ped::BuildPedMesh(document, plan, mesh, error)) {
        Check(false, "ped parts: " + error);
        return;
    }
    Check(plan.meshNodes.size() == 2 && mesh.positions.size() == 6 &&
              mesh.triangles.size() == 2 && mesh.materials.size() == 2 &&
              mesh.triangles[1].vertices[0] == 3 && mesh.triangles[1].material == 1,
          "ped parts merge vertices, indices and separate material slots");
    Check(mesh.joints[0][0] == 0 && mesh.joints[3][0] == 31 &&
              mesh.weights[0][0] == 1 && mesh.weights[3][0] == 1 &&
              mesh.usedJoints == std::vector<int>({0, 31}),
          "parts remap different skin joint orders and union their used bones");
    std::vector<uint8_t> skin;
    Check(ped::SkinStream(mesh, plan.boneOfJoint, plan.inverseBinds,
                          plan.inverseBindWords, skin, error) && skin[1] == 2,
          "the merged skin stream contains both parts' used bones");
    model::MeshData oversized;
    oversized.positions.resize(65530);
    Check(!ped::BuildPedMesh(document, plan, oversized, error) &&
              error.find("65535") != std::string::npos,
          "the combined vertex limit is checked across parts");
    cgltf_skin& other = document.data().skins[1];
    cgltf_node* saved = other.joints[0];
    other.joints[0] = other.joints[1];
    ped::SkeletonPlan duplicate;
    Check(!ped::PlanSkeleton(document, "ped", duplicate, error) &&
              error.find("duplicates") != std::string::npos,
          "a part cannot substitute or repeat the shared joints");
    other.joints[0] = saved;
    document.data().nodes[34].parent = &document.data().nodes[1];
    ped::SkeletonPlan differentFrame;
    Check(!ped::PlanSkeleton(document, "ped", differentFrame, error) &&
              error.find("atomic frame") != std::string::npos,
          "parts on different atomic frames are rejected");

    model::GltfDocument mismatch;
    ped::SkeletonPlan rejected;
    if (Load(L"ped_parts_bind", PedGlb(true, false, true), mismatch)) {
        Check(!ped::PlanSkeleton(mismatch, "ped", rejected, error) &&
                  error.find("inverse bind matrices") != std::string::npos,
              "parts with different inverse binds are rejected");
    }
    model::GltfDocument unskinned;
    if (Load(L"ped_parts_skin", PedGlb(true), unskinned)) {
        // Make only the second part lack weights; merging must not pad it.
        unskinned.data().nodes[34].mesh = &unskinned.data().meshes[0];
        ped::SkeletonPlan invalid;
        model::MeshData invalidMesh;
        Check(ped::PlanSkeleton(unskinned, "ped", invalid, error) &&
                  !ped::BuildPedMesh(unskinned, invalid, invalidMesh, error) &&
                  error.find("JOINTS_0") != std::string::npos,
              "each part needs its own skin attributes");
    }
}

void TestPedPartsValidation() {
    const std::wstring mod = TemporaryDirectory(L"validate_ped_parts");
    WriteAsset(mod, "peds/parts", R"({"loadedByName":true})", PedGlb(true, true));
    ValidationResult valid;
    RunValidate(mod, valid);
    Check(!valid.Has(validate::Severity::kError, ""),
          "validate accepts compatible ped parts" + valid.Dump());
    WriteAsset(mod, "peds/parts", R"({"loadedByName":true})", PedGlb(true, false, true));
    ValidationResult invalid;
    RunValidate(mod, invalid);
    Check(invalid.Has(validate::Severity::kError, "inverse bind matrices"),
          "validate reports incompatible ped parts" + invalid.Dump());
}

// Ped and clothing joints drop scale; bone matrices come from animation.
void TestJoints() {
    model::GltfDocument document;
    ped::SkeletonPlan plan;
    std::string error;
    if (!Load(L"frames_ped", PedGlb(), document) ||
        !ped::PlanSkeleton(document, "ped", plan, error)) {
        Check(false, "ped plan: " + error);
        return;
    }
    bool rigidFrames = true;
    size_t spine1 = 0;
    size_t belly = 0;
    for (size_t i = 0; i < plan.frames.size(); ++i) {
        rigidFrames = rigidFrames && model::IsRigid(plan.frames[i].local);
        spine1 = plan.frames[i].name == " Spine1" ? i : spine1;
        belly = plan.frames[i].name == "Belly" ? i : belly;
    }
    Check(rigidFrames && plan.rigid.size() == 1 &&
              Lists(plan.rigid, "b2", model::RigidReason::kJoint),
          "a scaled ped joint is rigid and reported, its children are not");
    // The spine node lists Spine1 before Belly; vanilla peds list Belly first.
    Check(spine1 != 0 && belly != 0 && spine1 < belly &&
              plan.frames[spine1].parent == plan.frames[belly].parent,
          "ped joints are created in the glb's child order");

    model::GltfDocument item;
    clothes::ClothesPlan clothing;
    std::vector<std::string> warnings;
    if (!Load(L"frames_clothes", ClothesItemGlb("ripped", 6, R"("scale":[2,2,2],)"), item) ||
        !clothes::PlanClothes(item, clothing, warnings, error)) {
        Check(false, "clothes plan: " + error);
        return;
    }
    Check(model::IsRigid(clothing.skeleton.nodes[1].local) &&
              CountReason(clothing.skeleton.rigid, model::RigidReason::kJoint) == 1,
          "a scaled clothing joint is rigid and reported");
}

// Spheres scale evenly; boxes follow the model axes.
void TestShapes() {
    model::Vec3 centre = {};
    float radius = 0.0f;
    model::Mat4 world = Scale(2, 2, 2);
    world.m[12] = 5.0f;
    Check(collision::PlaceSphere(world, 1.5f, centre, radius) && Near(radius, 3.0f) &&
              Near(centre.x, 5.0f),
          "a sphere takes an even scale");
    Check(collision::PlaceSphere(Scale(-2, -2, 2), 1.0f, centre, radius) && Near(radius, 2.0f),
          "a mirrored sphere keeps its size");
    Check(!collision::PlaceSphere(Scale(2, 1, 1), 1.0f, centre, radius) && Near(radius, 2.0f),
          "an uneven scale is refused and the sphere holds the scaled one");
    model::Vec3 min = {};
    model::Vec3 max = {};
    Check(collision::PlaceBox(Scale(2, 1, -1), {1, 2, 3}, min, max) && Near(max.x, 1.0f) &&
              Near(max.y, 1.0f) && Near(min.z, -1.5f),
          "a box takes scale and mirroring along the model axes");
    Check(collision::PlaceBox(TurnZ(kQuarterTurn), {1, 2, 3}, min, max) && Near(max.x, 1.0f) &&
              Near(max.y, 0.5f),
          "a box turned by a right angle swaps its extents");
    Check(!collision::PlaceBox(TurnZ(kEighthTurn), {1, 1, 1}, min, max) &&
              Near(max.x, 0.7071068f),
          "a box turned off the axes is refused and the box holds the turned one");
}

// The converter keeps a matrix a joint could not hold for clumps and notes
// what a joint drops; verify bakes normals as the loader does.
void TestConverterTransforms() {
    convert::Matrix4 mirror;
    mirror.At(0, 0) = -1.0;
    gltf::Node node;
    convert::SetNodeTransform(mirror, node);
    Check(node.hasMatrix && node.matrix[0] == -1.0f, "a mirrored node keeps its matrix");
    gltf::Node joint;
    Check(!convert::SetJointTransform(mirror, joint) && !joint.hasMatrix,
          "a joint drops a mirror and says so");
    convert::Matrix4 scaled;
    scaled.At(0, 0) = scaled.At(1, 1) = scaled.At(2, 2) = 2.0;
    gltf::Node scaledJoint;
    Check(convert::SetJointTransform(scaled, scaledJoint) && scaledJoint.scale[0] == 2.0f,
          "a joint keeps a plain scale");

    convert::Matrix4 stretch;
    stretch.At(0, 0) = 2.0;
    const convert::Vec3d normal = convert::TransformNormal(convert::NormalMatrix(stretch),
                                                           {0.70710678, 0.70710678, 0.0});
    const model::Vec3 loader = model::TransformNormal(model::NormalMatrix(Scale(2, 1, 1)),
                                                      {0.70710678f, 0.70710678f, 0.0f});
    Check(Near(static_cast<float>(normal.x), 0.4472136f) &&
              Near(static_cast<float>(normal.y), 0.8944272f) &&
              Near(static_cast<float>(normal.x), loader.x) &&
              Near(static_cast<float>(normal.y), loader.y),
          "verify bakes normals by the inverse transpose, as the loader");
}

}  // namespace

void RunFrameTests() {
    std::printf("frames\n");
    TestMatrixFlags();
    TestObjectFrames();
    TestClumpFrames();
    TestVehicleFrames();
    TestJoints();
    TestPedParts();
    TestPedPartsValidation();
    TestShapes();
    TestConverterTransforms();
}

}  // namespace tests
