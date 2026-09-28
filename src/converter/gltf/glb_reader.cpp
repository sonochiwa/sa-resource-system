#include "converter/gltf/glb_reader.h"

#include "converter/file_io.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <cstring>

namespace gltf {

namespace {

std::string ResultText(cgltf_result result) {
    switch (result) {
    case cgltf_result_data_too_short:
        return "data too short";
    case cgltf_result_unknown_format:
        return "unknown format";
    case cgltf_result_invalid_json:
        return "invalid JSON";
    case cgltf_result_invalid_gltf:
        return "invalid glTF";
    case cgltf_result_out_of_memory:
        return "out of memory";
    case cgltf_result_legacy_gltf:
        return "legacy glTF";
    default:
        return "error " + std::to_string(static_cast<int>(result));
    }
}

// cgltf records a mesh's extras only as offsets into the JSON chunk (it scans
// them for targetNames), unlike every other object's, which it copies into
// extras.data. Copies them the same way, with cgltf's allocator, so
// cgltf_free releases them.
void CopyMeshExtras(cgltf_data* data) {
    for (cgltf_size i = 0; i < data->meshes_count; ++i) {
        cgltf_extras& extras = data->meshes[i].extras;
        if (extras.data != nullptr || data->json == nullptr ||
            extras.end_offset <= extras.start_offset || extras.end_offset > data->json_size) {
            continue;
        }
        const cgltf_size size = extras.end_offset - extras.start_offset;
        extras.data = static_cast<char*>(data->memory.alloc_func(data->memory.user_data, size + 1));
        if (extras.data != nullptr) {
            std::memcpy(extras.data, data->json + extras.start_offset, size);
            extras.data[size] = '\0';
        }
    }
}
}

LoadedGlb::~LoadedGlb() {
    if (data != nullptr) {
        cgltf_free(data);
    }
}

bool LoadedGlb::Load(const std::filesystem::path& path, std::string& error) {
    if (!ReadFileBytes(path, bytes, error)) {
        return false;
    }
    cgltf_options options{};
    cgltf_result result = cgltf_parse(&options, bytes.data(), bytes.size(), &data);
    if (result == cgltf_result_success) {
        CopyMeshExtras(data);
        // Every buffer of a converter glb is the GLB binary chunk, so no path is needed.
        result = cgltf_load_buffers(&options, data, "");
    }
    if (result == cgltf_result_success) {
        result = cgltf_validate(data);
    }
    if (result != cgltf_result_success) {
        error = "cgltf cannot read " + PathToUtf8(path) + ": " + ResultText(result);
        return false;
    }
    if (data->file_type != cgltf_file_type_glb) {
        error = PathToUtf8(path) + " is not a glTF binary file";
        return false;
    }
    return true;
}

std::vector<uint8_t> LoadedGlb::ImageBytes(size_t image) const {
    const cgltf_buffer_view* view = data->images[image].buffer_view;
    if (view == nullptr || view->buffer->data == nullptr) {
        return {};
    }
    const uint8_t* begin = static_cast<const uint8_t*>(view->buffer->data) + view->offset;
    return std::vector<uint8_t>(begin, begin + view->size);
}

std::vector<float> ReadFloats(const cgltf_accessor* accessor, size_t& components) {
    components = cgltf_num_components(accessor->type);
    std::vector<float> values(accessor->count * components);
    cgltf_accessor_unpack_floats(accessor, values.data(), values.size());
    return values;
}

std::vector<uint32_t> ReadIndices(const cgltf_accessor* accessor) {
    std::vector<uint32_t> indices(accessor->count);
    for (size_t i = 0; i < indices.size(); ++i) {
        indices[i] = static_cast<uint32_t>(cgltf_accessor_read_index(accessor, i));
    }
    return indices;
}

void LocalMatrix(const cgltf_node* node, float matrix[16]) {
    cgltf_node_transform_local(node, matrix);
}

}
