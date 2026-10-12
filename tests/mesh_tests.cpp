#include "mesh_tests.h"

#include "model/gltf_document.h"
#include "model/mesh_data.h"
#include "model/transform.h"
#include "test_support.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace tests {
namespace {

// Four positions, the last two equal, the first with a negative zero; then
// the strip 0 1 2 3 and the list 0 2 1 as u16 indices.
std::string Binary() {
    const float positions[12] = {-0.0f, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1, 0};
    std::string bin(reinterpret_cast<const char*>(positions), sizeof(positions));
    const uint16_t indices[8] = {0, 1, 2, 3, 0, 2, 1, 0};
    bin.append(reinterpret_cast<const char*>(indices), sizeof(indices));
    return bin;
}

const char kPartsGlb[] =
    R"({"asset":{"version":"2.0"},"materials":[{"name":"a"},{"name":"b"}],)"
    R"("accessors":[)"
    R"({"bufferView":0,"componentType":5126,"type":"VEC3","count":4,"min":[0,0,0],"max":[1,1,0]},)"
    R"({"bufferView":0,"byteOffset":48,"componentType":5123,"type":"SCALAR","count":4},)"
    R"({"bufferView":0,"byteOffset":56,"componentType":5123,"type":"SCALAR","count":3}],)"
    R"("bufferViews":[{"buffer":0,"byteLength":64}],"buffers":[{"byteLength":64}],)"
    R"("meshes":[{"name":"parts","extras":{"gtasa":{"materialSlots":[1,0]}},"primitives":[)"
    R"({"attributes":{"POSITION":0},"indices":1,"mode":5,"material":0},)"
    R"({"attributes":{"POSITION":0},"indices":2,"material":1}]}]})";

bool Load(model::GltfDocument& document, const std::string& binary = Binary()) {
    const std::wstring path = TemporaryDirectory(L"mesh_parts") + L"\\parts.glb";
    WriteFile(path, MakeGlb(kPartsGlb, binary));
    std::string error;
    const bool loaded = document.Load(path, error);
    Check(loaded, "the parts glb loads: " + error);
    return loaded;
}

void TestPrimitives() {
    model::GltfDocument document;
    model::MeshData mesh;
    std::string error;
    if (!Load(document) ||
        !model::AppendMesh(document, &document.data().meshes[0], model::Identity(), mesh, error)) {
        Check(false, "the parts mesh appends: " + error);
        return;
    }
    const cgltf_material* materials = document.data().materials;
    Check(mesh.positions.size() == 4, "equal vertices stay apart, one per glTF vertex");
    Check(std::signbit(mesh.positions[0].x) && std::signbit(mesh.positions[0].y),
          "an identity bake keeps the stored bits, negative zeros included");
    Check(mesh.parts.size() == 2 && mesh.parts[0].strip && !mesh.parts[1].strip &&
              mesh.parts[0].indices == std::vector<uint32_t>({0, 1, 2, 3}) &&
              mesh.parts[1].indices == std::vector<uint32_t>({0, 2, 1}),
          "each primitive is a part in order, a strip as stored");
    Check(mesh.materials.size() == 2 && mesh.materials[0] == &materials[1] &&
              mesh.materials[1] == &materials[0] && mesh.parts.size() == 2 &&
              mesh.parts[0].material == 1 && mesh.parts[1].material == 0,
          "materialSlots order the material list, not the primitives");
    Check(mesh.triangles.size() == 3 && mesh.triangles[1].vertices[0] == 1 &&
              mesh.triangles[1].vertices[1] == 3 && mesh.triangles[1].vertices[2] == 2,
          "the odd strip triangle takes glTF's corner order");
    const model::MeshHeaderPlan header = model::PlanMeshHeader(mesh);
    Check(!header.strips && header.meshes.size() == 2 &&
              header.meshes[0].indices == std::vector<uint32_t>({0, 1, 2, 1, 3, 2}),
          "a strip among lists is drawn as the list of its triangles");
}

void TestStripHeader() {
    model::MeshData mesh;
    mesh.parts = {{0, true, {0, 1, 2, 2, 3, 3, 4, 5}}, {1, true, {5, 4, 3}}};
    const model::MeshHeaderPlan header = model::PlanMeshHeader(mesh);
    Check(header.strips && header.meshes.size() == 2 &&
              header.meshes[0].indices == mesh.parts[0].indices,
          "strips stay strips with their joints");
    Check(model::PartTriangles(mesh.parts[0]).size() == 2,
          "the degenerate joints of a strip are no triangles");
    Check(model::TrianglesOfParts(mesh.parts).size() == 3, "the triangle list spans the parts");
}

void TestAxisChange() {
    model::Mat4 gltf = model::Identity();
    gltf.m[12] = 0.1f;
    gltf.m[13] = 0.2f;
    gltf.m[14] = 0.3f;
    const model::Mat4 gta = model::GltfToGta(gltf);
    Check(gta.m[12] == 0.1f && gta.m[13] == -0.3f && gta.m[14] == 0.2f && gta.m[0] == 1.0f &&
              gta.m[5] == 1.0f && gta.m[10] == 1.0f && gta.m[3] == 0.0f &&
              !std::signbit(gta.m[7]),
          "the axis change copies every element and keeps the bottom row");
}

void TestNonFinitePositions() {
    for (const float invalid : {std::numeric_limits<float>::quiet_NaN(),
                                std::numeric_limits<float>::infinity(),
                                -std::numeric_limits<float>::infinity()}) {
        for (size_t component = 0; component < 3; ++component) {
            std::string binary = Binary();
            std::memcpy(binary.data() + component * sizeof(float), &invalid, sizeof(float));
            model::GltfDocument document;
            if (!Load(document, binary)) {
                continue;
            }
            model::MeshData mesh;
            std::string error;
            Check(!model::AppendMesh(document, &document.data().meshes[0], model::Identity(),
                                     mesh, error) &&
                      error.find("mesh parts: primitive 0: POSITION vertex 0") != std::string::npos &&
                      error.find("not finite") != std::string::npos,
                  "each non-finite coordinate is rejected with its mesh and vertex: " + error);
        }
    }
    std::string binary = Binary();
    const float large = std::numeric_limits<float>::max() / 2.0f;
    std::memcpy(binary.data(), &large, sizeof(float));
    model::GltfDocument document;
    if (Load(document, binary)) {
        model::Mat4 bake = model::Identity();
        bake.m[0] = 4.0f;
        model::MeshData mesh;
        std::string error;
        Check(!model::AppendMesh(document, &document.data().meshes[0], bake, mesh, error) &&
                  error.find("not finite") != std::string::npos,
              "a finite coordinate whose node transform overflows is rejected");
    }
}

}  // namespace

void RunMeshTests() {
    std::printf("mesh\n");
    TestPrimitives();
    TestStripHeader();
    TestAxisChange();
    TestNonFinitePositions();
}

}  // namespace tests
