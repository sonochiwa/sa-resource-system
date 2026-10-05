#include "model_tests.h"

#include "core/json.h"
#include "model/extras.h"
#include "model/gltf_document.h"
#include "test_support.h"
#include "texture/texture_settings.h"

#include <cstdio>
#include <string>

namespace tests {
namespace {

// cgltf keeps a mesh's extras only as offsets; the loader must still see
// them (format.md 6.2).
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
    Check(plain.lit && plain.normals && plain.pipeline == 0,
          "a mesh without extras keeps the defaults");
    Check(!car.lit && !car.normals, "mesh extras lit and normals are read");
    Check(car.pipeline == 0x53F2009A,
          "mesh extras pipeline vehicle is the vehicle pipeline ID");
}

// Material data the converter keeps from vanilla files (format.md 6.4): the
// specular plugin without a texture, MatFX dual texture and bump map, RW
// sampling in texture hints and exact breakable fragment colours.
void TestMaterialExtras() {
    const model::MaterialExtras extras = model::ParseMaterialExtras(
        R"({"gtasa":{"specular":{"factor":0},)"
        R"("dualTexture":{"texture":"detail","sourceBlend":5,"destinationBlend":6},)"
        R"("bumpMap":{"coefficient":0.5,"texture":"bump","bumpedTexture":"base"},)"
        R"("breakableColor":[0.1,0.2,0.3],"legacyColor":[60,255,0],)"
        R"("textureHints":{"dualTexture":{"filterMode":0,"addressU":4,"addressV":1}}}})");
    Check(extras.specularMap.present && extras.specularMap.factor == 0.0f &&
              extras.specularMap.texture.empty(),
          "a specular plugin without texture and factor 0 is kept");
    Check(extras.dualTexture.present && extras.dualTexture.texture == "detail" &&
              extras.dualTexture.sourceBlend == 5 && extras.dualTexture.destinationBlend == 6,
          "MatFX dual texture is read");
    Check(extras.bumpMap.present && extras.bumpMap.coefficient == 0.5f &&
              extras.bumpMap.texture == "bump" && extras.bumpMap.bumpedTexture == "base",
          "MatFX bump map is read");
    Check(extras.hasBreakableColor && extras.breakableColor[1] == 0.2f,
          "breakable fragment colours are read as stored");
    Check(extras.hints.dualTexture.filterMode == 0 && extras.hints.dualTexture.addressU == 4 &&
              extras.hints.dualTexture.addressV == 1 && extras.hints.baseColor.filterMode == -1,
          "texture hints carry RW filter and addressing values");
}

// textureSettings filter and wrap values (format.md 13.3): names, with
// nearest and linear taking the mip mode, and stored numbers.
void TestTextureSettings() {
    using texture::SettingsFilterAddressing;
    Check(SettingsFilterAddressing("linear", "repeat", "repeat", true) == 0x1106,
          "linear takes the mip mode the raster allows");
    Check(SettingsFilterAddressing("2", "repeat", "repeat", true) == 0x1102,
          "a number is the stored filter mode");
    Check(SettingsFilterAddressing("none", "border", "none", false) == 0x0400,
          "none and border are RW 0 and 4");
    Check(SettingsFilterAddressing("nearest", "clamp", "mirror", false) == 0x2301,
          "nearest, clamp and mirror");
    core::JsonValue value;
    std::string error;
    const char kValues[] = "[7,\"mipLinear\"]";
    const bool parsed = core::ParseJson(kValues, sizeof(kValues) - 1, value, error);
    Check(parsed && value.Items().size() == 2, "setting values parse: " + error);
    Check(value.Items().size() == 2 &&
              texture::SettingText(&value.Items()[0], "linear") == "7" &&
              texture::SettingText(&value.Items()[1], "linear") == "mipLinear" &&
              texture::SettingText(nullptr, "linear") == "linear",
          "setting values as text");
}

}  // namespace

void RunModelTests() {
    std::printf("model\n");
    TestMeshExtras();
    TestMaterialExtras();
    TestTextureSettings();
}

}  // namespace tests
