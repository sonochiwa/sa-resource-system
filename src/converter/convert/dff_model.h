#pragma once

#include "converter/formats/breakable.h"
#include "converter/formats/collision.h"
#include "converter/formats/effect2d.h"
#include "converter/formats/gta_plugins.h"
#include "converter/formats/material_effects.h"
#include "converter/formats/skin_plugins.h"
#include "converter/formats/uv_anim_dictionary.h"
#include "converter/formats/uv_anim_material.h"
#include "converter/librw_session.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Everything a vanilla DFF holds, as plain data: geometry and materials read
// by librw, frames and the Rockstar plugin chunks read by the tool's own
// parsers. Indices follow the file's stream order.
namespace convert {

struct SourceFrame {
    std::string name;
    int parent = -1;
    // Right, up and at axes, then the position, in the parent's space.
    std::array<float, 12> matrix{};
    bool hasHAnim = false;
    formats::HAnimFrame hanim;
};

struct SourceMaterial {
    formats::Rgba colour;
    float ambient = 1.0f;
    float specular = 1.0f;
    float diffuse = 1.0f;
    bool textured = false;
    std::string texture;
    // The DFF texture struct: filter mode (bits 0-7), U and V addressing.
    uint32_t filterAddressing = 0;
    bool hasEffects = false;
    formats::MaterialEffects effects;
    bool hasReflection = false;
    formats::ReflectionMaterial reflection;
    bool hasSpecularMaterial = false;
    formats::SpecularMaterial specularMaterial;
    // UV Animation plugin: the animations the material plays, by slot.
    std::vector<formats::UvAnimSlot> uvAnimations;
    // Graffiti tag layer: the material of an IDE tag model at index 1.
    bool tagLayer = false;
    // Breakable fragment materials: the stored colour floats, when they are
    // not whole bytes / 255 (the colour then holds the nearest bytes).
    bool hasBreakableColour = false;
    std::array<float, 3> breakableColour{};
};

struct SourceTriangle {
    std::array<uint16_t, 3> vertices{};
    uint16_t material = 0;
};

// One mesh of the Bin Mesh PLG, the order the engine draws: its material
// slot (the first slot holding the mesh's material) and its indices.
struct SourceMesh {
    uint16_t material = 0;
    std::vector<uint16_t> indices;
};

struct SourceGeometry {
    // The Geometry struct's format word: flags, texture coordinate set count.
    uint32_t format = 0;
    int texCoordSets = 0;
    int morphTargets = 0;
    std::vector<formats::Vec3> positions;
    std::vector<formats::Vec3> normals;
    std::vector<formats::Rgba> prelight;
    // Every UV set the geometry stores (rpMAXTEXCOORDS 8).
    std::array<std::vector<formats::Vec2>, 8> texCoords;
    std::vector<SourceTriangle> triangles;
    // The Bin Mesh PLG: triangle strips or lists.
    bool stripMeshes = false;
    std::vector<SourceMesh> meshes;
    std::vector<SourceMaterial> materials;
    formats::NightVertexColours night;
    std::vector<formats::Effect2d> effects;
    formats::Breakable breakable;
    bool hasSkin = false;
    formats::Skin skin;
};

struct SourceAtomic {
    int frame = -1;
    int geometry = -1;
    bool hasPipeline = false;
    uint32_t pipeline = 0;
};

struct SourceModel {
    std::vector<SourceFrame> frames;
    std::vector<SourceGeometry> geometries;
    std::vector<SourceAtomic> atomics;
    bool hasCollision = false;
    formats::ColModel collision;
    bool hasUvAnimations = false;
    // The UV Animation Dictionary in front of the clump.
    std::vector<formats::UvAnimation> uvAnimationDictionary;
    uint32_t lights = 0;
    // Plugin chunks and structures the conversion does not carry, one line each.
    std::vector<std::string> unsupported;
};

// Geometry format flags (rpGEOMETRY*).
constexpr uint32_t kGeometryPrelit = 0x08;
constexpr uint32_t kGeometryNormals = 0x10;
constexpr uint32_t kGeometryLight = 0x20;
constexpr uint32_t kGeometryModulate = 0x40;

bool LoadSourceModel(LibrwSession& session, std::vector<uint8_t>& bytes, SourceModel& model,
                     std::string& error);

// The triangles the engine draws: those of the meshes in order, strips
// without their degenerate joints; the triangle list when there are none.
std::vector<SourceTriangle> DrawnTriangles(const SourceGeometry& geometry);

// Notes the clump's lights, which the conversion drops: a light acts only in
// a world, and gta_sa.exe adds a clump to a world and walks its lights only
// inside RenderWare (RpWorldAddClump 0x751300 and RpClumpForAllLights
// 0x749C00 have no caller in game code).
void NoteClumpLights(const SourceModel& model, std::vector<std::string>& notes);

}
