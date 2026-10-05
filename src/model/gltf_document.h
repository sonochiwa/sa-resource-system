#pragma once

#include "model/extras.h"
#include "model/transform.h"

#include "cgltf.h"

#include <cstdint>
#include <string>
#include <vector>

namespace model {

// Bytes of a glb in memory; empty when there are none.
struct GlbView {
    const uint8_t* data = nullptr;
    size_t size = 0;
};

// The glb at the start of a buffer (the streaming buffer holds whole sectors),
// cut to the length its header states; empty when the buffer holds none.
GlbView GlbInBuffer(const uint8_t* data, size_t size);

// A loaded glb with its extras parsed once per object.
class GltfDocument {
public:
    GltfDocument() = default;
    GltfDocument(const GltfDocument&) = delete;
    GltfDocument& operator=(const GltfDocument&) = delete;
    ~GltfDocument();

    // Reads, parses and validates the glb. Rejects files that require an
    // extension outside format.md 5.1.
    // A glb already in memory (the streamed copy of the file at path) is
    // parsed instead of reading the file.
    bool Load(const std::wstring& path, std::string& error, const GlbView& inMemory = {});

    const cgltf_data& data() const { return *data_; }
    const NodeExtras& Node(const cgltf_node* node) const;
    const MeshExtras& Mesh(const cgltf_mesh* mesh) const;
    const MaterialExtras& Material(const cgltf_material* material) const;
    // The extras.gtasa of the first node with role root: the asset's data
    // (format.md 4); a null value without such a node.
    const core::JsonValue& RootData() const { return rootData_; }

    // The node's world transform in glTF axes.
    Mat4 World(const cgltf_node* node) const;
    // The node's transform in the space of `ancestor`, GTA axes: the product
    // of the local transforms between them, so a child gets its own local
    // transform as stored, bit for bit; identity for the node itself. For a
    // node outside the ancestor's subtree, the quotient of the world
    // transforms.
    Mat4 Relative(const cgltf_node* ancestor, const cgltf_node* node) const;
    // A transform in the space of a frame, both given with the node they come
    // from (nullptr for none) and their transform relative to `root`: the
    // transforms between the nodes as stored (Relative) when both are their
    // nodes' own, else BakeInto of the two.
    Mat4 Between(const cgltf_node* root, const cgltf_node* frameNode, const Mat4& frameWorld,
                 const cgltf_node* node, const Mat4& world) const;

    // The DDS image a texture names for the image (DdsImages), or nullptr.
    const cgltf_image* Dds(const cgltf_image* image) const;
    // The image is the DDS of another image: it is not a texture itself.
    bool IsDds(const cgltf_image* image) const;

private:
    std::vector<uint8_t> bytes_;
    cgltf_data* data_ = nullptr;
    std::vector<NodeExtras> nodes_;
    std::vector<MeshExtras> meshes_;
    std::vector<MaterialExtras> materials_;
    core::JsonValue rootData_;
    std::vector<int> dds_;
    std::vector<bool> isDds_;
};

// Per image, the index of the image that MSFT_texture_dds names on a
// texture whose source it is (the first such texture), else -1
// (format.md 13.1).
std::vector<int> DdsImages(const cgltf_data& data);

// An extension format.md 5.1 allows in extensionsUsed and extensionsRequired;
// the loader rejects a file that requires any other.
bool IsSupportedExtension(const char* name);

// The texture name an image registers under: its name, or for a URI image
// the file stem, with Blender's .NNN suffix removed.
std::string ImageTextureName(const cgltf_image* image);

}  // namespace model
