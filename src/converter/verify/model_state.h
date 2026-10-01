#pragma once

#include "converter/convert/transform.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// The part of a vehicle model the loader turns into RenderWare objects,
// described the same way for the vanilla DFF and for a glb read back, so the
// two can be compared field by field. Names are the frame and texture names
// the loader writes; vectors are GTA axes.
namespace verify {

struct FrameState {
    std::string name;
    // Name of the parent frame; empty for the clump root.
    std::string parent;
    convert::Matrix4 local;
    // Index into ModelState::geometries, or -1.
    int geometry = -1;
    // The frame's further atomics in stream order (clump objects and named
    // clumps hang several on one frame).
    std::vector<int> moreGeometries;
};

// Gives the frame the geometry as its first atomic, else as a further one.
void AddAtomic(FrameState& frame, int geometry);

struct VertexState {
    std::array<float, 3> position{};
    std::array<float, 3> normal{};
    // Every UV set (rpMAXTEXCOORDS 8); unused sets hold zeros.
    std::array<std::array<float, 2>, 8> texCoords{};
    std::array<uint8_t, 4> prelight{};
    std::array<uint8_t, 4> night{};
    // Skin influences in canonical order (SetSkin); zero for unskinned geometry.
    std::array<uint8_t, 4> bones{};
    std::array<float, 4> weights{};
};

// Stores the influences with a non-zero weight, one per bone (the engine sums
// the influences of a bone listed twice), heaviest first (ties by bone), and
// zeros in the unused slots, so that influence order and the bone index of a
// zero weight, which the engine ignores, do not count as differences.
void SetSkin(VertexState& vertex, const std::array<uint8_t, 4>& bones,
             const std::array<float, 4>& weights);

struct MaterialState {
    std::array<uint8_t, 4> colour{};
    std::string texture;
    float ambient = 1.0f;
    float diffuse = 1.0f;
    float specular = 1.0f;
    bool envMap = false;
    std::string envTexture;
    float envCoefficient = 0.0f;
    bool envFramebufferAlpha = false;
    bool reflection = false;
    // Scale X, Y, offset X, Y, shininess.
    std::array<float, 5> reflectionValues{};
    bool specularMaterial = false;
    float specularLevel = 0.0f;
    std::string specularTexture;
    // MatFX dual texture and bump map as text (MatFxKey), empty for none.
    std::string matFx;
    // Paint and lamp materials: the stored colour bytes, -1 for none.
    std::array<int, 3> legacyColour{-1, -1, -1};
};

struct GeometryState {
    bool normals = false;
    bool lit = false;
    bool prelit = false;
    bool night = false;
    bool modulate = false;
    int texCoordSets = 0;
    std::string pipeline;
    std::vector<VertexState> vertices;
    std::vector<std::array<uint32_t, 3>> triangles;
    // Material slot of each triangle.
    std::vector<int> triangleMaterials;
    std::vector<MaterialState> materials;
};

struct TextureState {
    std::string name;
    // The model's own dictionary holds the texture; vehicle.txd textures are
    // loaded by the game.
    bool own = false;
    // Runtime filter and addressing, RenderWare raster format and mip levels.
    uint32_t filterAddressing = 0;
    uint32_t rasterFormat = 0;
    size_t levels = 0;
    bool alpha = false;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba;
    // The DXT levels of the raster: the vanilla blocks, or those of the DDS
    // the loader takes from the content; empty for other rasters and for a
    // PNG the loader would compress itself.
    std::vector<std::vector<uint8_t>> blocks;
};

struct ShapeState {
    std::array<float, 3> centre{};
    // Sphere radius, or box size in size.
    float radius = 0.0f;
    std::array<float, 3> size{};
    int surface = 0;
    int piece = 0;
    int lighting = 0;
    // Byte 3 of a sphere or box surface.
    int light = 0;
};

struct FaceState {
    std::array<std::array<float, 3>, 3> corners{};
    int surface = 0;
    int lighting = 0;
};

struct CollisionState {
    bool present = false;
    std::array<float, 3> boundsMin{};
    std::array<float, 3> boundsMax{};
    std::array<float, 3> sphereCentre{};
    float sphereRadius = 0.0f;
    std::vector<ShapeState> spheres;
    std::vector<ShapeState> boxes;
    std::vector<FaceState> faces;
    std::vector<FaceState> shadowFaces;
};

// A 2dfx light: position, colour and the corona fields of extras.gtasa.
struct LightState {
    std::array<float, 3> position{};
    std::array<uint8_t, 4> colour{};
    std::string coronaTexture;
    std::string shadowTexture;
    // Far clip, point light range, corona size, shadow size.
    std::array<float, 4> distances{};
    int shadowIntensity = 0;
    int shadowZDistance = 0;
    int flash = 0;
    bool reflection = false;
    int flare = 0;
    // The 16-bit flag word, fog type bits included.
    int flags = 0;
    // The 76-byte light form stores no direction; the engine then uses the
    // default one.
    bool hasDirection = false;
    std::array<int, 3> direction{0, 0, 100};
};

struct ModelState {
    std::vector<FrameState> frames;
    std::vector<GeometryState> geometries;
    std::vector<TextureState> textures;
    // Model dictionary textures no material names (loose PNG files in the glb).
    std::vector<TextureState> looseTextures;
    CollisionState collision;
    std::vector<LightState> lights;
    // First textures of the paintjob dictionaries, in the engine's order.
    std::vector<TextureState> paintjobs;
};

// Canonical text of a material, used to pair triangles across the two sides.
std::string MaterialKey(const MaterialState& material);

// The MatFX dual texture and bump map of a material as text, the same from a
// DFF and from a glb; empty without either.
std::string MatFxKey(bool dual, const std::string& dualTexture, uint32_t sourceBlend,
                     uint32_t destinationBlend, bool bump, float coefficient,
                     const std::string& bumpTexture, const std::string& bumpedTexture);

// The derived modulate flag: some material colour is not opaque white.
bool NeedsModulate(const std::vector<MaterialState>& materials);

// Frame names compare as the engine's frame search does.
bool SameName(const std::string& a, const std::string& b);

}
