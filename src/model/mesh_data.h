#pragma once

#include "model/gltf_document.h"
#include "model/transform.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace model {

struct Color {
    uint8_t r, g, b, a;
};

// A tangent along +U and the sign w that gives the bitangent as
// w x cross(normal, tangent), as glTF TANGENT stores it.
struct Tangent {
    float x, y, z, w;
};

struct Triangle {
    uint32_t vertices[3];
    // Index into MeshData::materials.
    uint32_t material;
};

// UV sets past the first two a RenderWare geometry holds (rpMAXTEXCOORDS 8).
constexpr size_t kMaxMoreUvSets = 6;

// Vertex data of one future RW geometry, in GTA axes and in the space of the
// frame it will hang on. Attribute arrays are either empty or one entry per
// position.
struct MeshData {
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<float> uv0;
    std::vector<float> uv1;
    // TEXCOORD_2 and later, in set order; a set of a primitive without it
    // holds zeros.
    std::vector<std::vector<float>> moreUvs;
    std::vector<Color> colors;
    std::vector<Color> nightColors;
    // glTF TANGENT, or computed for normal mapping (model/tangents.h).
    std::vector<Tangent> tangents;
    // JOINTS_0 (indices into the skin's joints) and WEIGHTS_0, as stored.
    std::vector<std::array<uint8_t, 4>> joints;
    std::vector<std::array<float, 4>> weights;
    std::vector<Triangle> triangles;
    // The glTF material of each primitive, in order; nullptr stands for "no
    // material".
    std::vector<const cgltf_material*> materials;
    bool normalsWanted = true;
    bool lit = true;
};

// Appends every primitive of the mesh, transformed by `bake` (GTA axes,
// from the mesh node's space into the frame's space).
bool AppendMesh(const GltfDocument& document, const cgltf_mesh* mesh, const Mat4& bake,
                MeshData& out, std::string& error);

// Merges vertices whose every attribute is identical (format.md 3.5: the
// converter copies vertices that glTF tools would drop) and remaps triangles.
void WeldVertices(MeshData& mesh);

}  // namespace model
