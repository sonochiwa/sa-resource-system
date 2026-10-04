#include "collision_tests.h"

#include "collision/col_entry.h"
#include "collision/face_groups.h"
#include "collision/glb_collision.h"
#include "model/gltf_document.h"
#include "test_support.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace tests {
namespace {

uint32_t U32At(const std::vector<uint8_t>& bytes, size_t offset) {
    uint32_t value = 0;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

collision::Model SampleModel() {
    collision::Model model;
    model.boundsMin = {-1.0f, -1.0f, 0.0f};
    model.boundsMax = {1.0f, 1.0f, 2.0f};
    model.sphereCentre = {0.0f, 0.0f, 1.0f};
    model.sphereRadius = 1.5f;
    model.spheres.push_back({{0.0f, 0.0f, 1.0f}, 0.5f, {9, 0, 0x0F, 0}});
    model.boxes.push_back({{-1.0f, -1.0f, 0.0f}, {1.0f, 1.0f, 2.0f}, {1, 0, 0x0F, 0}});
    model.faces.vertices = {{0, 0, 0}, {128, 0, 0}, {0, 128, 0}};
    model.faces.faces.push_back({{0, 1, 2}, 4, 0x0F});
    model.shadow.vertices = {{0, 0, 256}, {128, 0, 256}, {0, 128, 256}};
    model.shadow.faces.push_back({{0, 2, 1}, 0, 0x0F});
    return model;
}

void TestCol3Layout() {
    std::vector<uint8_t> entry;
    std::string error;
    Check(collision::WriteCol3("lamppost1", 1226, SampleModel(), entry, error),
          "a COL3 entry is written: " + error);
    Check(entry.size() % 4 == 0 && std::memcmp(entry.data(), "COL3", 4) == 0,
          "a COL3 entry is aligned and tagged");
    Check(U32At(entry, 4) == entry.size() - 8, "the size field counts from after itself");
    // Flags: not empty and a shadow mesh; spheres start right after the header.
    Check(U32At(entry, 80) == (2 | 16), "flags mark a non-empty model with a shadow mesh");
    Check(U32At(entry, 84) + 4 == 120, "spheres follow the 120-byte header");
    Check(U32At(entry, 88) + 4 == 140, "boxes follow the sphere");
    Check(U32At(entry, 108) == 1, "the shadow face count is stored");
    const uint32_t vertices = U32At(entry, 96) + 4;
    const uint32_t faces = U32At(entry, 100) + 4;
    Check(vertices == 168 && faces == 188, "vertices, aligned to four bytes, then faces");
    Check(U32At(entry, 112) + 4 == 196 && U32At(entry, 116) + 4 == 216,
          "shadow vertices and faces follow the faces");

    std::vector<uint8_t> file = entry;
    std::vector<uint8_t> empty;
    collision::WriteCol3("empty", 7, collision::Model{}, empty, error);
    file.insert(file.end(), empty.begin(), empty.end());
    file.resize(file.size() + 64, 0);
    std::vector<collision::Entry> entries;
    Check(collision::SplitArchive(file, entries, error) && entries.size() == 2,
          "an archive splits into its entries, trailing zeros ignored: " + error);
    Check(entries.size() == 2 && entries[0].name == "lamppost1" && entries[0].modelId == 1226 &&
              entries[0].bytes == entry && entries[1].name == "empty" &&
              U32At(entries[1].bytes, 80) == 0,
          "names, model IDs and bytes of the entries");
    file[entry.size()] = 'X';
    entries.clear();
    Check(!collision::SplitArchive(file, entries, error), "a broken entry is rejected");
    std::memset(entry.data() + 8, 'a', 22);
    entries.clear();
    Check(!collision::SplitArchive(entry, entries, error),
          "an entry name without its terminating zero is rejected");
}

void TestCol3Limits() {
    std::vector<uint8_t> bytes;
    std::string error;
    Check(!collision::WriteCol3("a_name_of_22_letters__", 1, collision::Model{}, bytes, error),
          "a name longer than 21 characters is rejected, not cut");
    Check(collision::WriteCol3("a_name_of_21_letters_", 1, collision::Model{}, bytes, error),
          "a name of 21 characters fits: " + error);
    collision::Model many;
    many.spheres.resize(0x10000);
    Check(!collision::WriteCol3("many", 1, many, bytes, error),
          "65536 spheres do not fit the 16-bit count");
}

// Faces in a row: the first count around x = 0, the rest around x = 100 m.
collision::FaceMesh TwoClusters(size_t near, size_t far) {
    collision::FaceMesh mesh;
    for (size_t i = 0; i < near + far; ++i) {
        const int16_t x = static_cast<int16_t>((i < near ? 0 : 12800) + (i % 10) * 64);
        const int16_t y = static_cast<int16_t>((i / 10) * 64);
        const uint16_t base = static_cast<uint16_t>(mesh.vertices.size());
        mesh.vertices.push_back({x, y, 0});
        mesh.vertices.push_back({static_cast<int16_t>(x + 32), y, 0});
        mesh.vertices.push_back({x, static_cast<int16_t>(y + 32), 16});
        mesh.faces.push_back({{base, static_cast<uint16_t>(base + 1),
                               static_cast<uint16_t>(base + 2)},
                              0, 0x0F});
    }
    return mesh;
}

void TestFaceGroups() {
    Check(collision::GroupFaces(TwoClusters(40, 40)).empty(),
          "80 faces get no face groups, as in the vanilla files");
    const collision::FaceMesh mesh = TwoClusters(60, 40);
    const std::vector<collision::FaceGroup> groups = collision::GroupFaces(mesh);
    bool tiled = !groups.empty() && groups.front().first == 0 && groups.back().last == 99;
    bool small = true;
    bool apart = true;
    bool hold = true;
    for (size_t g = 0; g < groups.size(); ++g) {
        tiled = tiled && (g == 0 || groups[g].first == groups[g - 1].last + 1);
        small = small && groups[g].last - groups[g].first + 1 <= 50;
        apart = apart && !(groups[g].first <= 59 && groups[g].last >= 60);
        for (uint16_t f = groups[g].first; f <= groups[g].last; ++f) {
            for (const uint16_t corner : mesh.faces[f].corners) {
                for (size_t axis = 0; axis < 3; ++axis) {
                    const float value = mesh.vertices[corner][axis] / 128.0f;
                    hold = hold && value >= groups[g].min[axis] && value <= groups[g].max[axis];
                }
            }
        }
    }
    Check(tiled && small, "groups cover the faces in order, at most 50 each");
    Check(apart, "the cut falls between the two clusters");
    Check(hold, "each group box holds the corners of its faces");
    Check(collision::GroupFaces(mesh).size() == groups.size(), "grouping is deterministic");

    collision::Model model;
    model.faces = mesh;
    model.groups = groups;
    std::vector<uint8_t> entry;
    std::string error;
    collision::WriteCol3("grouped", 1, model, entry, error);
    const uint32_t faces = U32At(entry, 100) + 4;
    Check((U32At(entry, 80) & 8) != 0 && U32At(entry, faces - 4) == groups.size(),
          "the group count sits right before the faces, with flag 8");
    uint16_t last = 0;
    std::memcpy(&last, entry.data() + faces - 4 - 2, sizeof(last));
    Check(last == groups.back().last, "the groups precede their count");
}

// A root, a collision mesh of two primitives sharing four corners, a sphere
// and a box; root and mesh extras are spliced in.
std::string CollisionGlb(const std::string& rootExtras, const std::string& meshCollision,
                         const std::string& secondMaterial) {
    const float positions[] = {0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0};
    const uint16_t first[] = {0, 1, 2, 0, 2, 3};
    const uint16_t second[] = {1, 2, 3, 0};
    std::string binary(reinterpret_cast<const char*>(positions), sizeof(positions));
    binary.append(reinterpret_cast<const char*>(first), sizeof(first));
    binary.append(reinterpret_cast<const char*>(second), sizeof(second));
    const std::string json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
        R"("buffers":[{"byteLength":68}],"bufferViews":[)"
        R"({"buffer":0,"byteOffset":0,"byteLength":48},)"
        R"({"buffer":0,"byteOffset":48,"byteLength":12},)"
        R"({"buffer":0,"byteOffset":60,"byteLength":6}],"accessors":[)"
        R"({"bufferView":0,"componentType":5126,"count":4,"type":"VEC3"},)"
        R"({"bufferView":1,"componentType":5123,"count":6,"type":"SCALAR"},)"
        R"({"bufferView":2,"componentType":5123,"count":3,"type":"SCALAR"}],)"
        R"("materials":[{"extras":{"gtasa":{"surface":"TARMAC"}}},)" +
        secondMaterial +
        R"(],"meshes":[{"primitives":[)"
        R"({"attributes":{"POSITION":0},"indices":1,"material":0},)"
        R"({"attributes":{"POSITION":0},"indices":2,"material":1}]}],"nodes":[)"
        R"({"children":[1,2,3],"extras":{"gtasa":{"role":"root","formatVersion":1)" +
        rootExtras +
        R"(}}},{"mesh":0,"extras":{"gtasa":{"collision":{"shape":"mesh")" + meshCollision +
        R"(}}}},{"translation":[1,2,3],"extras":{"gtasa":{"collision":)"
        R"({"shape":"sphere","radius":0.5,"surface":"TARMAC","piece":2}}}},)"
        R"({"extras":{"gtasa":{"collision":{"shape":"box","size":[2,4,6]}}}}]})";
    return MakeGlb(json, binary);
}

const char kGrassMaterial[] =
    R"({"extras":{"gtasa":{"surface":"GRASS_SHORT_LUSH","lighting":{"day":3,"night":4}}}})";

bool Build(const std::wstring& directory, const std::string& glb,
           const collision::Rules& rules, collision::Model& model, std::string& error) {
    const std::wstring path = directory + L"\\collision.glb";
    WriteFile(path, glb);
    model::GltfDocument document;
    return document.Load(path, error) && collision::BuildModel(document, rules, model, error);
}

void TestBuildModel() {
    const std::wstring directory = TemporaryDirectory(L"collision");
    collision::Model model;
    std::string error;
    const bool built = Build(directory,
                             CollisionGlb("", R"(,"faceOrder":[[0,1],[1,1],[0,1]])",
                                          kGrassMaterial),
                             collision::kWorldObjectRules, model, error);
    Check(built, "a world object's collision compiles: " + error);
    if (!built) {
        return;
    }
    const std::vector<collision::Face>& faces = model.faces.faces;
    Check(faces.size() == 3 && faces[0].material == 1 && faces[1].material == 9 &&
              faces[2].material == 1,
          "faceOrder interleaves the primitives' triangles");
    Check(faces.size() == 3 && faces[0].corners == std::array<uint16_t, 3>{0, 1, 2} &&
              faces[2].corners == std::array<uint16_t, 3>{0, 2, 3},
          "each run takes the next triangles of its primitive");
    Check(model.faces.vertices.size() == 4, "corners at one stored position share a vertex");
    Check(faces.size() == 3 && faces[0].lighting == 0x0F && faces[1].lighting == 0x43,
          "world objects default to day 15 night 0; a material's lighting wins");
    Check(model.spheres.size() == 1 && model.spheres[0].centre == std::array<float, 3>{1, -3, 2} &&
              model.spheres[0].surface.material == 1 && model.spheres[0].surface.piece == 2,
          "a sphere sits at its node's origin in GTA axes");
    Check(model.boxes.size() == 1 && model.boxes[0].min == std::array<float, 3>{-1, -2, -3} &&
              model.boxes[0].max == std::array<float, 3>{1, 2, 3},
          "a box spans its size around its node");
    Check(model.boundsMin == std::array<float, 3>{-1, -3.5f, -3} &&
              model.boundsMax == std::array<float, 3>{1.5f, 2, 3},
          "bounds without collisionBounds hold every shape and vertex");
    Check(model.groups.empty(), "three faces get no face groups");

    collision::Model vehicle;
    Check(Build(directory, CollisionGlb("", "", kGrassMaterial), collision::kVehicleRules,
                vehicle, error) &&
              vehicle.faces.faces.size() == 3 && vehicle.faces.faces[0].lighting == 0xFF &&
              vehicle.faces.faces[2].material == 9,
          "vehicles default to day and night 15; without faceOrder primitives follow in "
          "order: " + error);

    collision::Model rejected;
    Check(!Build(directory, CollisionGlb("", R"(,"faceOrder":[[0,1],[1,1]])", kGrassMaterial),
                 collision::kWorldObjectRules, rejected, error) &&
              error.find("faceOrder") != std::string::npos,
          "a faceOrder that leaves triangles out is rejected");
    Check(!Build(directory, CollisionGlb("", "", "{}"), collision::kWorldObjectRules, rejected,
                 error) &&
              error.find("collision material") != std::string::npos,
          "a primitive without a collision material is rejected, for every model");
    Check(!Build(directory, CollisionGlb(R"(,"collisionBounds":{"min":[0,0,0]})", "",
                                         kGrassMaterial),
                 collision::kWorldObjectRules, rejected, error) &&
              error.find("collisionBounds") != std::string::npos,
          "collisionBounds without all four values is rejected");
    const std::string bounds =
        R"(,"collisionBounds":{"min":[-5,-5,-5],"max":[5,5,5],"center":[0,0,0],"radius":9})";
    Check(Build(directory, CollisionGlb(bounds, "", kGrassMaterial),
                collision::kWorldObjectRules, rejected, error) &&
              rejected.boundsMax == std::array<float, 3>{5, 5, 5} && rejected.sphereRadius == 9,
          "collisionBounds are taken as given: " + error);
}

void TestEmptyVehicleCollision() {
    const std::wstring directory = TemporaryDirectory(L"collision");
    const std::wstring path = directory + L"\\empty.glb";
    WriteFile(path, MakeGlb(R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
                            R"("nodes":[{"extras":{"gtasa":{"role":"root","formatVersion":1}}}]})"));
    model::GltfDocument document;
    collision::Model model;
    std::string error;
    Check(document.Load(path, error) &&
              collision::BuildModel(document, collision::kWorldObjectRules, model, error),
          "a world object without collision nodes gets an empty model: " + error);
    Check(!collision::BuildModel(document, collision::kVehicleRules, model, error),
          "a vehicle without collision is rejected");
}

}  // namespace

void RunCollisionTests() {
    std::printf("collision\n");
    TestCol3Layout();
    TestCol3Limits();
    TestFaceGroups();
    TestBuildModel();
    TestEmptyVehicleCollision();
}

}  // namespace tests
