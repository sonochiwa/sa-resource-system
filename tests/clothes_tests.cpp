#include "clothes_tests.h"

#include "clothes/clothes_keys.h"
#include "clothes/clothes_plan.h"
#include "clothes/clothes_texture_sizes.h"
#include "test_support.h"
#include "texture_tests.h"

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace tests {
namespace {

// Byte offsets of the test item's buffer: positions of the three shapes,
// _VERTEX_ID, JOINTS_0, WEIGHTS_0, normal's indices, the inverse bind
// matrices and other indices for fat.
constexpr size_t kPositions = 0;
constexpr size_t kVertexIds = 144;
constexpr size_t kJoints = 160;
constexpr size_t kWeights = 176;
constexpr size_t kIndices = 240;
constexpr size_t kInverseBinds = 252;
constexpr size_t kOtherIndices = 380;
constexpr size_t kNormals = 392;
constexpr size_t kUvs = 440;
constexpr size_t kBufferSize = 472;
// The glb vertex order: vanilla vertex 2, 0, 1, then a copy of 2.
constexpr float kVertexIdValues[] = {2.0f, 0.0f, 1.0f, 2.0f};

template <typename T>
void Put(std::vector<uint8_t>& buffer, size_t offset, const T& value) {
    std::memcpy(buffer.data() + offset, &value, sizeof(T));
}

std::string Base64(const std::vector<uint8_t>& bytes) {
    static const char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string text;
    for (size_t i = 0; i < bytes.size(); i += 3) {
        const uint32_t chunk = (bytes[i] << 16) |
                               (i + 1 < bytes.size() ? bytes[i + 1] << 8 : 0) |
                               (i + 2 < bytes.size() ? bytes[i + 2] : 0);
        text += kAlphabet[(chunk >> 18) & 63];
        text += kAlphabet[(chunk >> 12) & 63];
        text += i + 1 < bytes.size() ? kAlphabet[(chunk >> 6) & 63] : '=';
        text += i + 2 < bytes.size() ? kAlphabet[chunk & 63] : '=';
    }
    return text;
}

// Vanilla vertex v of shape s stands at GTA (v + 100 s, 2 v, 3 v), which glTF
// stores as (x, z, -y).
std::vector<uint8_t> Buffer() {
    std::vector<uint8_t> buffer(kBufferSize, 0);
    for (size_t shape = 0; shape < 3; ++shape) {
        for (size_t k = 0; k < 4; ++k) {
            const float v = kVertexIdValues[k];
            const float gltf[3] = {v + 100.0f * static_cast<float>(shape), 3.0f * v, -2.0f * v};
            Put(buffer, kPositions + shape * 48 + k * 12, gltf);
        }
    }
    for (size_t k = 0; k < 4; ++k) {
        Put(buffer, kVertexIds + k * 4, kVertexIdValues[k]);
        Put(buffer, kWeights + k * 16, 1.0f);
    }
    const uint16_t indices[6] = {1, 2, 0, 3, 2, 1};
    const uint16_t other[6] = {1, 2, 0, 1, 3, 2};
    Put(buffer, kIndices, indices);
    Put(buffer, kOtherIndices, other);
    for (size_t matrix = 0; matrix < 2; ++matrix) {
        for (size_t i = 0; i < 4; ++i) {
            Put(buffer, kInverseBinds + matrix * 64 + i * 20, 1.0f);
        }
    }
    for (size_t k = 0; k < 4; ++k) {
        Put(buffer, kNormals + k * 12 + 4, 1.0f);
        Put(buffer, kUvs + k * 8, kVertexIdValues[k] * 0.5f);
    }
    return buffer;
}

std::string Mesh(int position, int indices, int streams) {
    const std::string normal = (streams & 1) ? R"(,"NORMAL":9)" : "";
    const std::string uv = (streams & 2) ? R"(,"TEXCOORD_0":10)" : "";
    const std::string extras = (streams & 4) ? R"(,"extras":{"gtasa":{"normals":false}})" : "";
    return R"({"primitives":[{"attributes":{"POSITION":)" + std::to_string(position) +
           normal + uv + R"(,"JOINTS_0":4,"WEIGHTS_0":5,"_VERTEX_ID":3},"indices":)" +
           std::to_string(indices) + "}]" + extras + "}";
}

std::string ShapeNode(const char* shape, int mesh) {
    return R"({"mesh":)" + std::to_string(mesh) + R"(,"skin":0,"extras":{"gtasa":{"bodyShape":")" +
           shape + R"("}}})";
}

clothes::TextureFile TextureHeader(const char* name, uint32_t width, uint32_t height) {
    const std::string png = TestPng(width, height);
    return {name, std::vector<uint8_t>(png.begin(), png.end())};
}

void TestBodyTextureSizes() {
    std::vector<clothes::TextureFile> files = {
        TextureHeader("torso", 8, 16), TextureHeader("TORSO_FAT", 8, 16),
        TextureHeader("torso_ripped", 8, 16), TextureHeader("legs", 4, 8),
        TextureHeader("legs_fat", 4, 8), TextureHeader("unused", 2, 2)};
    std::string error;
    Check(clothes::CheckTextureSizes(files, error),
          "body variants match; independent families and unused images may differ");
    files[1] = TextureHeader("torso_fat", 16, 16);
    Check(!clothes::CheckTextureSizes(files, error) &&
              error.find("matching dimensions") != std::string::npos,
          "body variants reject a different width");
    files[1] = TextureHeader("torso_fat", 8, 8);
    Check(!clothes::CheckTextureSizes(files, error), "body variants reject a different height");
    files[1].png.clear();
    Check(!clothes::CheckTextureSizes(files, error) &&
              error.find("dimensions cannot be read") != std::string::npos,
          "clothing dictionary rejects an unreadable image header");
}

}  // namespace

// The skin lists Pelvis before its parent Root, so the loader must reorder.
std::string ClothesItemGlb(const char* rippedShape, int fatIndices,
                           const std::string& pelvisTransform, int streams) {
    const std::string json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[)"
        R"({"name":"item","children":[1,3,4,5],)"
        R"("extras":{"gtasa":{"role":"root"}}},)"
        R"({"name":"Root","children":[2],"extras":{"gtasa":{"boneId":0}}},)"
        R"({"name":"Pelvis",)" + pelvisTransform + R"("extras":{"gtasa":{"boneId":1}}},)" +
        ShapeNode("normal", 0) + "," + ShapeNode("fat", 1) + "," + ShapeNode(rippedShape, 2) +
        R"(],"skins":[{"joints":[2,1],"inverseBindMatrices":7}],"meshes":[)" +
        Mesh(0, 6, streams) + "," + Mesh(1, fatIndices, streams) + "," + Mesh(2, 6, streams) +
        R"(],"buffers":[{"byteLength":472,"uri":"data:application/octet-stream;base64,)" +
        Base64(Buffer()) +
        R"("}],"bufferViews":[{"buffer":0,"byteLength":472}],"accessors":[)"
        R"({"bufferView":0,"byteOffset":0,"componentType":5126,"count":4,"type":"VEC3"},)"
        R"({"bufferView":0,"byteOffset":48,"componentType":5126,"count":4,"type":"VEC3"},)"
        R"({"bufferView":0,"byteOffset":96,"componentType":5126,"count":4,"type":"VEC3"},)"
        R"({"bufferView":0,"byteOffset":144,"componentType":5126,"count":4,"type":"SCALAR"},)"
        R"({"bufferView":0,"byteOffset":160,"componentType":5121,"count":4,"type":"VEC4"},)"
        R"({"bufferView":0,"byteOffset":176,"componentType":5126,"count":4,"type":"VEC4"},)"
        R"({"bufferView":0,"byteOffset":240,"componentType":5123,"count":6,"type":"SCALAR"},)"
        R"({"bufferView":0,"byteOffset":252,"componentType":5126,"count":2,"type":"MAT4"},)"
        R"({"bufferView":0,"byteOffset":380,"componentType":5123,"count":6,"type":"SCALAR"},)"
        R"({"bufferView":0,"byteOffset":392,"componentType":5126,"count":4,"type":"VEC3"},)"
        R"({"bufferView":0,"byteOffset":440,"componentType":5126,"count":4,"type":"VEC2"}]})";
    return MakeGlb(json);
}

namespace {

bool Plan(const std::wstring& directory, const std::string& glb, clothes::ClothesPlan& plan,
          std::string& error) {
    const std::wstring path = directory + L"\\item.glb";
    WriteFile(path, glb);
    model::GltfDocument document;
    std::vector<std::string> warnings;
    return document.Load(path, error) && clothes::PlanClothes(document, plan, warnings, error);
}

void TestKeys() {
    Check(clothes::UppercaseKey("afro") == 0xE7EA8D1Eu, "clothes key of afro");
    Check(clothes::UppercaseKey("Afro") == clothes::UppercaseKey("AFRO"),
          "clothes keys ignore case");
    Check(clothes::ModelFileKey("afro") == 0xCD3635F5u, "clothes key of afro.dff");
    Check(clothes::TextureFileKey("player_torso") == 0xD5CC7D59u,
          "clothes key of player_torso.txd");
}

void TestPlan() {
    const std::wstring directory = TemporaryDirectory(L"clothes");
    clothes::ClothesPlan plan;
    std::string error;
    const bool planned = Plan(directory, ClothesItemGlb("ripped", 6), plan, error);
    Check(planned, "clothes plan: " + error);
    if (!planned) {
        return;
    }
    const clothes::ClothesSkeleton& skeleton = plan.skeleton;
    Check(skeleton.nodes.size() == 2 && skeleton.nodes[0].boneId == 0 &&
              skeleton.nodes[1].boneId == 1 && skeleton.nodes[1].parent == 0 && !skeleton.rebind,
          "clothes joints in depth-first order from the root joint");
    for (size_t shape = 0; shape < clothes::kShapeCount; ++shape) {
        const model::MeshData& mesh = plan.meshes[shape];
        bool ordered = mesh.positions.size() == 3;
        for (size_t v = 0; ordered && v < 3; ++v) {
            const float x = static_cast<float>(v) + 100.0f * static_cast<float>(shape);
            ordered = mesh.positions[v].x == x && mesh.positions[v].y == 2.0f * v &&
                      mesh.positions[v].z == 3.0f * v && mesh.joints[v][0] == 1;
        }
        Check(ordered, std::string("clothes ") + clothes::kShapeNames[shape] +
                           ": vanilla vertex order restored, copy dropped, joints renumbered");
        const bool triangles = mesh.triangles.size() == 2 && mesh.triangles[0].vertices[0] == 0 &&
                               mesh.triangles[0].vertices[1] == 1 &&
                               mesh.triangles[0].vertices[2] == 2 &&
                               mesh.triangles[1].vertices[0] == 2 &&
                               mesh.triangles[1].vertices[1] == 1 &&
                               mesh.triangles[1].vertices[2] == 0;
        Check(triangles, std::string("clothes ") + clothes::kShapeNames[shape] +
                             ": triangles on vanilla vertices");
    }
    clothes::ClothesPlan rejected;
    Check(!Plan(directory, ClothesItemGlb("thin", 6), rejected, error) &&
              error.find("ripped") != std::string::npos,
          "clothes without a ripped mesh are rejected");
    clothes::ClothesPlan different;
    Check(!Plan(directory, ClothesItemGlb("ripped", 8), different, error) &&
              error.find("index buffers") != std::string::npos,
          "clothes whose fat triangles differ are rejected");
}

}  // namespace

void RunClothesTests() {
    TestKeys();
    TestPlan();
    TestBodyTextureSizes();
    const std::wstring directory = TemporaryDirectory(L"clothes-streams");
    for (int streams : {1, 2, 7}) {
        clothes::ClothesPlan plan;
        std::string error;
        Check(!Plan(directory, ClothesItemGlb("ripped", 6, "", streams), plan, error) &&
                  error.find("body blending") != std::string::npos,
              "clothes reject absent UVs/normals or disabled normals: " + error);
    }
}

}  // namespace tests
