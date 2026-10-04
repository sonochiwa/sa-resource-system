#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Entries of the game's COL files: splitting an archive and writing COL3
// entries (the layout CFileLoader::LoadCollisionModelVer3 reads).
namespace collision {

// CColSurface: material, piece, lighting (day in the low nibble, night in the
// high one) and a fourth byte no engine code reads.
struct Surface {
    uint8_t material = 0;
    uint8_t piece = 0;
    uint8_t lighting = 0;
    uint8_t light = 0;
};

struct Sphere {
    std::array<float, 3> centre{};
    float radius = 0.0f;
    Surface surface;
};

struct Box {
    std::array<float, 3> min{};
    std::array<float, 3> max{};
    Surface surface;
};

// CColTriangle: three corners, material and lighting.
struct Face {
    std::array<uint16_t, 3> corners{};
    uint8_t material = 0;
    uint8_t lighting = 0;
};

// ColHelpers::TFaceGroup: the box around the faces first..last, inclusive.
struct FaceGroup {
    std::array<float, 3> min{};
    std::array<float, 3> max{};
    uint16_t first = 0;
    uint16_t last = 0;
};

// Vertices are fixed point with 7 fraction bits, as COL2 and later store them.
struct FaceMesh {
    std::vector<std::array<int16_t, 3>> vertices;
    std::vector<Face> faces;
};

struct Model {
    std::array<float, 3> boundsMin{};
    std::array<float, 3> boundsMax{};
    std::array<float, 3> sphereCentre{};
    float sphereRadius = 0.0f;
    std::vector<Sphere> spheres;
    std::vector<Box> boxes;
    FaceMesh faces;
    std::vector<FaceGroup> groups;
    FaceMesh shadow;
};

// One entry of a COL file, header included.
struct Entry {
    std::string name;
    uint16_t modelId = 0;
    std::vector<uint8_t> bytes;
};

// The header's name field holds 22 bytes with the terminating zero: the
// loaders key the name with CKeyGen::GetUppercaseKey, which reads up to it.
constexpr size_t kMaxEntryName = 21;

// Splits a COL file into its entries; zero bytes after the last one are
// padding. False with a reason for anything else.
bool SplitArchive(const std::vector<uint8_t>& file, std::vector<Entry>& entries,
                  std::string& error);

// A COL3 entry under the name and model ID of the entry it replaces. False
// with a reason when the name or a count does not fit its header field.
bool WriteCol3(const std::string& name, uint16_t modelId, const Model& model,
               std::vector<uint8_t>& bytes, std::string& error);

}  // namespace collision
