#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct cgltf_data;
struct cgltf_accessor;
struct cgltf_node;

namespace gltf {

// A glTF binary file parsed and validated by cgltf, with its buffers loaded.
// Images are not decoded; external image URIs are left unresolved.
class LoadedGlb {
public:
    LoadedGlb() = default;
    ~LoadedGlb();
    LoadedGlb(const LoadedGlb&) = delete;
    LoadedGlb& operator=(const LoadedGlb&) = delete;

    bool Load(const std::filesystem::path& path, std::string& error);
    const cgltf_data* Data() const { return data; }
    // Bytes of an embedded image, empty when the image is a URI.
    std::vector<uint8_t> ImageBytes(size_t image) const;

private:
    // cgltf keeps pointers into the file bytes.
    std::vector<uint8_t> bytes;
    cgltf_data* data = nullptr;
};

// Accessor contents as floats, normalized integers scaled to 0..1.
std::vector<float> ReadFloats(const cgltf_accessor* accessor, size_t& components);
std::vector<uint32_t> ReadIndices(const cgltf_accessor* accessor);
// The node's local transform as a column-major 4x4 matrix.
void LocalMatrix(const cgltf_node* node, float matrix[16]);

}
