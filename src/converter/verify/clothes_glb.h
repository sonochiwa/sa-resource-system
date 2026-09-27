#pragma once

#include "converter/convert/clothes_scene.h"
#include "converter/convert/transform.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// A clothes glb read back the way the loader reads it: every body-shape mesh
// in vanilla vertex order (restored through _VERTEX_ID), the skin's joints in
// hierarchy order, and the materials of normal's primitives.
namespace verify {

struct ClothesShape {
    std::vector<std::array<float, 3>> positions;
    std::vector<std::array<float, 3>> normals;
    std::array<std::vector<std::array<float, 2>>, 2> texCoords;
    std::vector<std::array<uint8_t, 4>> joints;
    std::vector<std::array<float, 4>> weights;
    // Corners and primitive index of every triangle, primitive by primitive.
    std::vector<std::array<uint32_t, 3>> triangles;
    std::vector<uint32_t> triangleMaterials;
    size_t primitives = 0;
    // The mesh stores _VERTEX_ID; without it the stored order is used.
    bool vertexIds = false;
    // glb vertices that repeat a vanilla vertex; the first one read is kept.
    size_t copies = 0;
    // Copies whose data differs from the kept vertex, and the largest
    // difference of any attribute value.
    size_t conflicts = 0;
    float copyDelta = 0.0f;
};

struct ClothesMaterial {
    std::array<uint8_t, 4> colour{};
    float ambient = 1.0f;
    float diffuse = 1.0f;
    float specular = 1.0f;
    bool textured = false;
    // The Reflection Material plugin kept without an environment map.
    bool reflection = false;
    std::array<float, 5> reflectionValues{};
};

struct ClothesGlb {
    std::array<ClothesShape, convert::kShapeCount> shapes;
    // Per joint of normal's skin: bone ID, parent joint (-1 for the root) and
    // inverse bind matrix in GTA axes.
    std::vector<int32_t> boneIds;
    std::vector<int> parents;
    std::vector<convert::Matrix4> inverseBinds;
    // The root joint's rest transform relative to the model root times its
    // inverse bind matrix (GTA axes): identity when the meshes are bound in
    // the joints' rest space, as the clothes builder needs them.
    convert::Matrix4 bindChange;
    std::vector<ClothesMaterial> materials;
};

// Loader problems (missing or repeated bodyShape, inconsistent _VERTEX_ID...)
// go to problems; false only when the file cannot be read.
bool ReadClothesGlb(const std::filesystem::path& path, ClothesGlb& glb,
                    std::vector<std::string>& problems, std::string& error);

}
