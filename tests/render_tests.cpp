#include "render_tests.h"

#include "model/gltf_document.h"
#include "model/pbr_spec.h"
#include "model/tangents.h"
#include "test_support.h"
#include "texture/image.h"

#include <cmath>
#include <string>

namespace tests {
namespace {

bool Near(float a, float b) {
    return std::fabs(a - b) < 1e-4f;
}

// Materials: 0 converted vanilla (metallic 0, roughness 1), 1 a lamp lens
// with the editor emissive, 2 every PBR texture with emissive strength, 3
// only factors differing from the converter's.
constexpr char kMaterialsJson[] = R"({
  "asset": {"version": "2.0"},
  "extensionsUsed": ["KHR_materials_emissive_strength"],
  "images": [{"uri": "base.png"}, {"uri": "orm.png"}, {"uri": "normal.png"},
             {"uri": "glow.png"}, {"uri": "vehiclelightson128.png"}],
  "textures": [{"source": 0}, {"source": 1}, {"source": 2}, {"source": 3}, {"source": 4}],
  "materials": [
    {"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0}},
    {"pbrMetallicRoughness": {"metallicFactor": 0}, "emissiveTexture": {"index": 4},
     "emissiveFactor": [1, 1, 1], "extras": {"gtasa": {"light": "headlightLeft"}}},
    {"pbrMetallicRoughness": {"baseColorTexture": {"index": 0, "texCoord": 1},
                              "metallicRoughnessTexture": {"index": 1},
                              "metallicFactor": 0.5, "roughnessFactor": 0.25},
     "normalTexture": {"index": 2, "scale": 0.8},
     "occlusionTexture": {"index": 1, "strength": 0.6},
     "emissiveTexture": {"index": 3}, "emissiveFactor": [1, 0.5, 0],
     "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 4}},
     "extras": {"gtasa": {"textureHints": {"normal": {"compression": "none"}}}}},
    {"pbrMetallicRoughness": {"metallicFactor": 0, "roughnessFactor": 0.5}}
  ]
})";

void TestDescribePbr() {
    const std::wstring directory = TemporaryDirectory(L"render_materials");
    WriteFile(directory + L"\\materials.glb", MakeGlb(kMaterialsJson));
    model::GltfDocument document;
    std::string error;
    Check(document.Load(directory + L"\\materials.glb", error), "PBR test glb loads: " + error);
    if (!error.empty()) {
        return;
    }
    const cgltf_data& data = document.data();
    Check(!model::DescribePbr(document, &data.materials[0]).present,
          "converted vanilla material keeps the stock look");
    Check(!model::DescribePbr(document, &data.materials[1]).present,
          "lamp lens emissive is only an editor preview");
    const model::PbrSpec full = model::DescribePbr(document, &data.materials[2]);
    Check(full.present && Near(full.metallic, 0.5f) && Near(full.roughness, 0.25f),
          "PBR factors are read");
    Check(full.metallicRoughness.name == "orm" && full.normal.name == "normal" &&
              full.occlusion.name == "orm" && full.emissive.name == "glow",
          "PBR textures are named after their images");
    Check(Near(full.normalScale, 0.8f) && Near(full.occlusionStrength, 0.6f),
          "normal scale and occlusion strength are read");
    Check(Near(full.emissiveFactor[0], 4.0f) && Near(full.emissiveFactor[1], 2.0f) &&
              Near(full.emissiveFactor[2], 0.0f),
          "emissive factor includes KHR_materials_emissive_strength");
    Check(model::IsSupportedExtension("KHR_materials_emissive_strength") &&
              !model::IsSupportedExtension("KHR_materials_clearcoat"),
          "KHR_materials_emissive_strength may be required");
    Check(full.baseColorTexCoord == 1, "base colour UV set is kept");
    Check(document.Material(&data.materials[2]).hints.normal.normalMap &&
              document.Material(&data.materials[2]).hints.normal.compression == "none",
          "normal texture hint is a normal map hint");
    Check(model::DescribePbr(document, &data.materials[3]).present,
          "a roughness factor other than 1 selects the PBR path");
}

// A quad in the XY plane facing +Z, U along +X and V along -Y (V down).
model::MeshData Quad(bool mirroredUv) {
    model::MeshData mesh;
    mesh.positions = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
    mesh.normals.assign(4, model::Vec3{0, 0, 1});
    const float u0 = mirroredUv ? 1.0f : 0.0f;
    const float u1 = mirroredUv ? 0.0f : 1.0f;
    mesh.uv0 = {u0, 1, u1, 1, u1, 0, u0, 0};
    mesh.triangles = {{{0, 1, 2}, 0}, {{0, 2, 3}, 0}};
    return mesh;
}

void TestTangents() {
    const std::vector<model::Tangent> tangents = model::MeshTangents(Quad(false), 0);
    bool along = tangents.size() == 4;
    for (const model::Tangent& t : tangents) {
        along = along && Near(t.x, 1) && Near(t.y, 0) && Near(t.z, 0) && t.w == 1.0f;
    }
    Check(along, "tangents run along +U with the bitangent along -V");

    const std::vector<model::Tangent> mirrored = model::MeshTangents(Quad(true), 0);
    bool flipped = mirrored.size() == 4;
    for (const model::Tangent& t : mirrored) {
        flipped = flipped && Near(t.x, -1) && t.w == -1.0f;
    }
    Check(flipped, "mirrored UVs give the opposite tangent and handedness");

    model::MeshData supplied = Quad(false);
    supplied.tangents.assign(4, model::Tangent{0, 1, 0, -1});
    const std::vector<model::Tangent> kept = model::MeshTangents(supplied, 0);
    Check(kept.size() == 4 && Near(kept[0].y, 1) && kept[0].w == -1.0f,
          "glb tangents are used when every vertex has one");

    model::MeshData partial = Quad(false);
    partial.tangents.assign(4, model::Tangent{0, 1, 0, -1});
    partial.tangents[2].w = 0.0f;
    const std::vector<model::Tangent> computed = model::MeshTangents(partial, 0);
    Check(computed.size() == 4 && Near(computed[0].x, 1),
          "tangents are computed when a primitive lacked TANGENT");

    model::MeshData noUv = Quad(false);
    noUv.uv0.clear();
    Check(model::MeshTangents(noUv, 0).empty(), "no tangents without the UV set");
}

void TestNormalSwizzle() {
    texture::RgbaImage image;
    image.width = 1;
    image.height = 1;
    image.pixels = {200, 100, 255, 255};
    texture::SwizzleNormalMap(image);
    Check(image.alpha && image.pixels[0] == 255 && image.pixels[1] == 100 &&
              image.pixels[2] == 0 && image.pixels[3] == 200,
          "normal maps move X into alpha and keep Y in green");
}

}  // namespace

void RunRenderTests() {
    TestDescribePbr();
    TestTangents();
    TestNormalSwizzle();
}

}  // namespace tests
