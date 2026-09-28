#pragma once

#include "model/extras.h"
#include "model/transform.h"

#include "cgltf.h"

#include <cstdint>
#include <string>
#include <vector>

namespace model {

// A loaded glb with its extras parsed once per object.
class GltfDocument {
public:
    GltfDocument() = default;
    GltfDocument(const GltfDocument&) = delete;
    GltfDocument& operator=(const GltfDocument&) = delete;
    ~GltfDocument();

    // Reads, parses and validates the glb. Rejects files that require an
    // extension outside format.md section 3.1.
    bool Load(const std::wstring& path, std::string& error);

    const cgltf_data& data() const { return *data_; }
    const NodeExtras& Node(const cgltf_node* node) const;
    const MeshExtras& Mesh(const cgltf_mesh* mesh) const;
    const MaterialExtras& Material(const cgltf_material* material) const;

    // The node's world transform in glTF axes.
    Mat4 World(const cgltf_node* node) const;

private:
    std::vector<uint8_t> bytes_;
    cgltf_data* data_ = nullptr;
    std::vector<NodeExtras> nodes_;
    std::vector<MeshExtras> meshes_;
    std::vector<MaterialExtras> materials_;
};

// An extension format.md 3.1 allows in extensionsUsed and extensionsRequired;
// the loader rejects a file that requires any other.
bool IsSupportedExtension(const char* name);

// The texture name an image registers under: its name, or for a URI image
// the file stem, with Blender's .NNN suffix removed.
std::string ImageTextureName(const cgltf_image* image);

}  // namespace model
