#include "model_tests.h"

#include "model/gltf_document.h"
#include "test_support.h"

#include <cstdio>
#include <string>

namespace tests {
namespace {

// cgltf keeps a mesh's extras only as offsets; the loader must still see
// them (format.md 4.4).
const char kMeshExtrasGlb[] =
    R"({"asset":{"version":"2.0"},"meshes":[)"
    R"({"name":"plain","primitives":[]},)"
    R"({"name":"car","primitives":[],"extras":{"gtasa":{"lit":false,"normals":false,)"
    R"("pipeline":"vehicle"}}}]})";

void TestMeshExtras() {
    const std::wstring root = TemporaryDirectory(L"model");
    const std::wstring path = root + L"\\mesh.glb";
    WriteFile(path, MakeGlb(kMeshExtrasGlb));
    model::GltfDocument document;
    std::string error;
    const bool loaded = document.Load(path, error);
    Check(loaded, "a glb with mesh extras loads: " + error);
    if (!loaded) {
        return;
    }
    const cgltf_data& data = document.data();
    const model::MeshExtras& plain = document.Mesh(&data.meshes[0]);
    const model::MeshExtras& car = document.Mesh(&data.meshes[1]);
    Check(plain.lit && plain.normals && plain.pipeline.empty(),
          "a mesh without extras keeps the defaults");
    Check(!car.lit && !car.normals, "mesh extras lit and normals are read");
    Check(car.pipeline == "vehicle" && model::PipelineId(car.pipeline) == 0x53F2009A,
          "mesh extras pipeline vehicle is the vehicle pipeline ID");
}

}  // namespace

void RunModelTests() {
    std::printf("model\n");
    TestMeshExtras();
}

}  // namespace tests