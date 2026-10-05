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

// One primitive as an engine mesh: its indices into the geometry's vertices,
// a triangle strip or a triangle list (format.md 5.5).
struct MeshPart {
    // Index into MeshData::materials.
    uint32_t material = 0;
    bool strip = false;
    std::vector<uint32_t> indices;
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
    // The mesh's usedJoints (format.md 6.3), from the first mesh that sets it.
    std::vector<int> usedJoints;
    // Every triangle of the parts in order, strip joints (degenerate strip
    // triangles) left out: the geometry's triangle list.
    std::vector<Triangle> triangles;
    // The primitives in order; empty for a mesh built from triangles only,
    // whose engine meshes RenderWare sorts out itself.
    std::vector<MeshPart> parts;
    // The glTF material of each primitive in material list order (the
    // primitive order unless the mesh sets materialSlots); nullptr stands for
    // "no material".
    std::vector<const cgltf_material*> materials;
    bool normalsWanted = true;
    bool lit = true;
};

// Appends the vertices and the primitives of the mesh, transformed by `bake`
// (GTA axes, from the mesh node's space into the frame's space). Vertices are
// taken as stored, one per glTF vertex; primitives that read the same
// accessors share them.
bool AppendMesh(const GltfDocument& document, const cgltf_mesh* mesh, const Mat4& bake,
                MeshData& out, std::string& error);

// The triangles of a part in draw order: a list by threes, a strip with
// glTF's alternating corner order and without its degenerate triangles.
std::vector<Triangle> PartTriangles(const MeshPart& part);

// The engine meshes of a geometry (RpMeshHeader): the parts in order, kept as
// strips when every part is one, else all as lists, strips unrolled by
// PartTriangles.
struct MeshHeaderPlan {
    bool strips = false;
    std::vector<MeshPart> meshes;
};
MeshHeaderPlan PlanMeshHeader(const MeshData& mesh);

// The triangle list of the parts (MeshData::triangles).
std::vector<Triangle> TrianglesOfParts(const std::vector<MeshPart>& parts);

}  // namespace model
