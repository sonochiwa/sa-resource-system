#pragma once

#include <cstdint>
#include <string>

// The extras.gtasa vocabulary of format version 1 that the loader reads.
namespace model {

struct NodeExtras {
    bool present = false;
    std::string role;
    std::string side;
    int index = 0;
    std::string state;
    std::string lod;
    std::string motion;
    std::string renderPath;
    std::string dummy;
    std::string upgradeSlot;
    // Joints: the stock bone tag (format.md 6.1), -1 when absent.
    int boneId = -1;
    // Clothing mesh nodes: normal, fat or ripped (format.md 6.2).
    std::string bodyShape;
    // Root node only.
    int formatVersion = 0;
    // Effect, corona and collision nodes are data, never frames.
    bool effect = false;
    bool corona = false;
    bool collision = false;
};

// Pipeline Set plugin value of a mesh.pipeline name; 0 for the default.
uint32_t PipelineId(const std::string& name);

struct MeshExtras {
    bool normals = true;
    bool lit = true;
    // "building", "buildingDayNight" or "vehicle"; empty for the default.
    std::string pipeline;
};

struct EnvMapExtras {
    bool present = false;
    // "wave" or "camera".
    std::string mode;
    // Optional; the engine uses its white texture without one.
    std::string texture;
    float coefficient = 1.0f;
    bool frameBufferAlpha = false;
    // The extras carry Reflection Material values; without them the engine
    // keeps the plugin's defaults, as for a DFF material without its chunk.
    bool reflection = false;
    float scale[2] = {1.0f, 1.0f};
    float transScale[2] = {1.0f, 1.0f};
    float shininess = 0.0f;
};

// The Reflection Material plugin of a material without an environment map.
struct ReflectionExtras {
    bool present = false;
    float scale[2] = {1.0f, 1.0f};
    float transScale[2] = {1.0f, 1.0f};
    float shininess = 0.0f;
};

struct SpecularExtras {
    bool present = false;
    float factor = 0.0f;
    std::string texture;
};

// Texture hints of one texture slot (format.md 10.2).
struct TextureHint {
    // auto, none, bc1, bc2 or bc3.
    std::string compression = "auto";
    // The material states compression other than auto.
    bool explicitCompression = false;
    bool mipmaps = true;
    // The normal slot: the raster holds X in alpha and Y in green (10.2).
    bool normalMap = false;
};

struct TextureHints {
    TextureHint baseColor;
    TextureHint envMap;
    TextureHint specular;
    TextureHint metallicRoughness;
    TextureHint normal;
    TextureHint occlusion;
    TextureHint emissive;
};

struct MaterialExtras {
    std::string paint;
    std::string light;
    bool plate = false;
    bool plateBack = false;
    bool remap = false;
    bool dirt = false;
    bool uvAnimations = false;
    float ambient = 1.0f;
    float diffuse = 1.0f;
    float specular = 1.0f;
    EnvMapExtras envMap;
    ReflectionExtras reflection;
    SpecularExtras specularMap;
    TextureHints hints;
};

// Each parser takes the raw extras JSON of the object (may be null) and
// reads its "gtasa" member. Malformed JSON leaves the defaults.
NodeExtras ParseNodeExtras(const char* json);
MeshExtras ParseMeshExtras(const char* json);
MaterialExtras ParseMaterialExtras(const char* json);

// The name a textureRef resolves to: the file stem of a URI, or an image
// name with Blender's .NNN suffix removed.
std::string TextureRefName(const std::string& reference);

// Removes a Blender duplicate suffix such as ".001".
std::string StripBlenderSuffix(const std::string& name);

}  // namespace model
