#pragma once

#include "core/json.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The extras.gtasa vocabulary that the loader reads.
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
    // Joints: the stock bone tag (format.md 6.3), -1 when absent.
    int boneId = -1;
    // Joints (format.md 6.3): the flag and pad words of the joint's inverse
    // bind matrix, and on the joint that carries the HAnim hierarchy its flags
    // and key frame size.
    std::array<uint32_t, 4> inverseBindWords{};
    uint32_t hierarchyFlags = 0;
    int32_t keyFrameSize = 36;
    // Clothing mesh nodes: normal, fat or ripped (format.md 8.2).
    std::string bodyShape;
    // Effect, corona and collision nodes are data, never frames.
    bool effect = false;
    bool corona = false;
    bool collision = false;
};

struct MeshExtras {
    bool normals = true;
    bool lit = true;
    // Pipeline Set plugin ID of "building", "buildingDayNight" or "vehicle";
    // 0 for "default", which writes no plugin data so the engine chooses as
    // for a DFF atomic without the plugin (format.md 6.2).
    uint32_t pipeline = 0;
    // The material list position of each primitive's material (format.md
    // 6.2); empty for the primitive order.
    std::vector<int> materialSlots;
    // The skin's used-bone list as indices into the node's skin joints, in
    // stored order (format.md 6.3); empty for the default list.
    std::vector<int> usedJoints;
};

// True when the slots give each of `primitives` primitives its own position.
bool IsSlotPermutation(const std::vector<int>& slots, size_t primitives);

struct EnvMapExtras {
    bool present = false;
    // "wave" or "camera".
    std::string mode;
    // Optional; the engine uses its white texture without one.
    std::string texture;
    float coefficient = 1.0f;
    bool frameBufferAlpha = false;
    // Any of scale, transScale and shininess is present: the Reflection
    // Material plugin is attached, the absent ones at the engine defaults
    // below. None present: no plugin data, so the engine keeps those same
    // defaults, as for a DFF material without the chunk (format.md 6.4).
    bool reflection = false;
    float scale[2] = {1.0f, 1.0f};
    float transScale[2] = {1.0f, 1.0f};
    float shininess = 1.0f;
};

// The Reflection Material plugin of a material without an environment map.
struct ReflectionExtras {
    bool present = false;
    float scale[2] = {1.0f, 1.0f};
    float transScale[2] = {1.0f, 1.0f};
    float shininess = 1.0f;
};

// The Specular Material plugin as stored: present whenever the material has
// the key, a factor of 0 or an empty texture name included.
struct SpecularExtras {
    bool present = false;
    float factor = 0.0f;
    std::string texture;
};

// MatFX dual texture: the second texture and the RW blend functions.
struct DualTextureExtras {
    bool present = false;
    std::string texture;
    int32_t sourceBlend = 0;
    int32_t destinationBlend = 0;
};

// MatFX bump map: the strength, the bump texture and the bumped texture.
struct BumpMapExtras {
    bool present = false;
    float coefficient = 0.0f;
    std::string texture;
    std::string bumpedTexture;
};

// Texture hints of one texture slot (format.md 13.2).
struct TextureHint {
    // auto, none, bc1, bc2 or bc3.
    std::string compression = "auto";
    // The material states compression other than auto.
    bool explicitCompression = false;
    bool mipmaps = true;
    // The normal slot: the raster holds X in alpha and Y in green (13.2).
    bool normalMap = false;
    // The metallicRoughness and occlusion slots: linear values, whose mip
    // levels average them as stored (13.2).
    bool data = false;
    // The RW filter mode and addressing as stored, which replace the glTF
    // sampler's; -1 when absent.
    int filterMode = -1;
    int addressU = -1;
    int addressV = -1;
};

struct TextureHints {
    TextureHint baseColor;
    TextureHint envMap;
    TextureHint specular;
    TextureHint dualTexture;
    TextureHint bumpMap;
    TextureHint bumpedTexture;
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
    DualTextureExtras dualTexture;
    BumpMapExtras bumpMap;
    TextureHints hints;
    // Breakable fragment materials: the stored colour floats, when the
    // material has them.
    bool hasBreakableColor = false;
    float breakableColor[3] = {};
};

// Characters an engine frame name holds (the frame name plugin's 24-byte
// field).
constexpr size_t kMaxFrameName = 23;

// False, with the reason, for a frame name longer than kMaxFrameName: every
// loader rejects such a model rather than cut or replace the name.
bool CheckFrameName(const std::string& name, std::string& error);

// Each parser takes the raw extras JSON of the object (may be null) and
// reads its "gtasa" member. Malformed JSON leaves the defaults.
NodeExtras ParseNodeExtras(const char* json);
MeshExtras ParseMeshExtras(const char* json);
MaterialExtras ParseMaterialExtras(const char* json);
// The whole gtasa object of the root node: the asset's data (format.md 4);
// a null value without one.
core::JsonValue ParseRootData(const char* json);

// Whether a textureRef is a uri (it holds a '/' or ends in .png) rather than
// an image name.
bool IsUriReference(const std::string& reference);

// The name a textureRef resolves to: the file stem of a URI (UriTextureName),
// or an image name with Blender's .NNN suffix removed.
std::string TextureRefName(const std::string& reference);

// The texture name a uri stands for: the file stem of its decoded path.
std::string UriTextureName(const std::string& uri);

// Removes a Blender duplicate suffix such as ".001".
std::string StripBlenderSuffix(const std::string& name);

}  // namespace model
