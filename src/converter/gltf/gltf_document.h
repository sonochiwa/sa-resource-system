#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// An in-memory glTF 2.0 asset with a single binary buffer, built by the
// converter and written by glb_writer. Objects refer to each other by index;
// -1 means none. Extras are complete JSON objects ("{\"gtasa\":{...}}").
namespace gltf {

enum class ComponentType {
    UnsignedByte,
    UnsignedShort,
    UnsignedInt,
    Float,
};

enum class AccessorType {
    Scalar,
    Vec2,
    Vec3,
    Vec4,
    Mat4,
};

struct BufferView {
    size_t offset = 0;
    size_t length = 0;
};

struct Accessor {
    int bufferView = -1;
    ComponentType component = ComponentType::Float;
    AccessorType type = AccessorType::Scalar;
    size_t count = 0;
    bool normalized = false;
    bool hasBounds = false;
    std::array<float, 3> min{};
    std::array<float, 3> max{};
};

struct Image {
    std::string name;
    // Either a relative URI or an embedded PNG (a DDS with isDds) in bufferView.
    std::string uri;
    int bufferView = -1;
    bool isDds = false;
    // The DDS image of this PNG, which MSFT_texture_dds names on every
    // texture of the PNG; an image without a texture gets one for it.
    int dds = -1;
};

// Filters and wrap modes use the glTF enum values (9728 NEAREST, 10497 REPEAT...).
struct Sampler {
    int magFilter = 0;
    int minFilter = 0;
    int wrapS = 10497;
    int wrapT = 10497;
};

struct Texture {
    int image = -1;
    int sampler = -1;
};

enum class AlphaMode {
    Opaque,
    Mask,
    Blend,
};

struct Material {
    std::string name;
    std::array<float, 4> baseColor{1.0f, 1.0f, 1.0f, 1.0f};
    int baseColorTexture = -1;
    int baseColorTexCoord = 0;
    // Written with emissive factor 1 when set.
    int emissiveTexture = -1;
    int emissiveTexCoord = 0;
    AlphaMode alphaMode = AlphaMode::Opaque;
    std::string extras;
};

struct Attribute {
    std::string name;
    int accessor = -1;
};

// KHR_materials_variants: the material a primitive uses under a variant.
struct VariantMapping {
    int variant = -1;
    int material = -1;
};

struct Primitive {
    std::vector<Attribute> attributes;
    int indices = -1;
    int material = -1;
    // TRIANGLE_STRIP instead of TRIANGLES.
    bool strip = false;
    std::vector<VariantMapping> variants;
};

struct Mesh {
    std::string name;
    std::vector<Primitive> primitives;
    std::string extras;
};

enum class LightType {
    Point,
    Spot,
};

struct Light {
    std::string name;
    LightType type = LightType::Point;
    std::array<float, 3> color{1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float range = 0.0f;
    float innerConeAngle = 0.0f;
    float outerConeAngle = 0.785398163f;
};

struct Node {
    std::string name;
    std::vector<int> children;
    int mesh = -1;
    // Skin of the mesh; skinned mesh nodes only.
    int skin = -1;
    int light = -1;
    // A matrix (column-major) is written only for transforms that are not a
    // rotation and positive scale.
    bool hasMatrix = false;
    std::array<float, 16> matrix{};
    std::array<float, 3> translation{0.0f, 0.0f, 0.0f};
    std::array<float, 4> rotation{0.0f, 0.0f, 0.0f, 1.0f};
    std::array<float, 3> scale{1.0f, 1.0f, 1.0f};
    std::string extras;
};

struct Skin {
    std::string name;
    std::vector<int> joints;
    // A MAT4 accessor with one matrix per joint.
    int inverseBindMatrices = -1;
};

enum class AnimationPath {
    Translation,
    Rotation,
    Scale,
};

// Linear interpolation from key times in seconds (input) to values (output).
struct AnimationSampler {
    int input = -1;
    int output = -1;
    std::string extras;
};

struct AnimationChannel {
    int sampler = -1;
    int node = -1;
    AnimationPath path = AnimationPath::Rotation;
};

struct Animation {
    std::string name;
    std::vector<AnimationSampler> samplers;
    std::vector<AnimationChannel> channels;
    std::string extras;
};

class Document {
public:
    // Appends bytes to the binary buffer at a four-byte boundary.
    int AddBufferView(const void* data, size_t size);
    // Tightly packed floats; bounds are written for POSITION accessors.
    int AddFloatAccessor(const std::vector<float>& values, AccessorType type, bool bounds);
    int AddByteAccessor(const std::vector<uint8_t>& values, AccessorType type, bool normalized);
    int AddShortAccessor(const std::vector<uint16_t>& values, AccessorType type, bool normalized);
    // Unsigned short indices when every vertex index fits, else unsigned int.
    int AddIndexAccessor(const std::vector<uint32_t>& indices, size_t vertexCount);
    int AddNode(Node node);

    std::string generator;
    std::string sceneName;
    std::vector<int> sceneNodes;
    std::vector<uint8_t> binary;
    std::vector<BufferView> bufferViews;
    std::vector<Accessor> accessors;
    std::vector<Image> images;
    std::vector<Sampler> samplers;
    std::vector<Texture> textures;
    std::vector<Material> materials;
    std::vector<Mesh> meshes;
    std::vector<Light> lights;
    std::vector<Node> nodes;
    std::vector<Skin> skins;
    std::vector<Animation> animations;
    // KHR_materials_variants variant names.
    std::vector<std::string> variants;
};

size_t ComponentCount(AccessorType type);

}
