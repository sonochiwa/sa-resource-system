#include "model/gltf_document.h"

#include "core/file.h"
#include "core/json.h"
#include "core/module.h"

#include <cstring>
#include <vector>

namespace model {
namespace {

constexpr char kDdsExtension[] = "MSFT_texture_dds";

// Extensions format.md 5.1 allows in extensionsUsed and
// extensionsRequired.
constexpr const char* kSupportedExtensions[] = {
    "KHR_lights_punctual",   "KHR_materials_variants", "KHR_texture_transform",
    "KHR_mesh_quantization", "MSFT_texture_dds",       "KHR_texture_basisu",
    "KHR_materials_emissive_strength",
};

const char* ResultName(cgltf_result result) {
    switch (result) {
    case cgltf_result_data_too_short: return "data too short";
    case cgltf_result_unknown_format: return "not a glTF file";
    case cgltf_result_invalid_json: return "invalid JSON";
    case cgltf_result_invalid_gltf: return "invalid glTF";
    case cgltf_result_out_of_memory: return "out of memory";
    case cgltf_result_legacy_gltf: return "glTF 1.0";
    default: return "cannot load";
    }
}

// cgltf records a mesh's extras only as offsets into the JSON chunk (it scans
// them for targetNames), unlike every other object's, which it copies into
// extras.data. Copies them the same way, with cgltf's allocator, so
// cgltf_free releases them.
void CopyMeshExtras(cgltf_data* data) {
    for (cgltf_size i = 0; i < data->meshes_count; ++i) {
        cgltf_extras& extras = data->meshes[i].extras;
        if (extras.data || !data->json || extras.end_offset <= extras.start_offset ||
            extras.end_offset > data->json_size) {
            continue;
        }
        const cgltf_size size = extras.end_offset - extras.start_offset;
        extras.data = static_cast<char*>(data->memory.alloc_func(data->memory.user_data, size + 1));
        if (extras.data) {
            std::memcpy(extras.data, data->json + extras.start_offset, size);
            extras.data[size] = '\0';
        }
    }
}

}  // namespace

bool IsSupportedExtension(const char* name) {
    for (const char* allowed : kSupportedExtensions) {
        if (std::strcmp(name, allowed) == 0) {
            return true;
        }
    }
    return false;
}

GltfDocument::~GltfDocument() {
    if (data_) {
        cgltf_free(data_);
    }
}

bool GltfDocument::Load(const std::wstring& path, std::string& error, const GlbView& inMemory) {
    if (inMemory.data) {
        bytes_.assign(inMemory.data, inMemory.data + inMemory.size);
    } else if (!core::ReadWholeFile(path, bytes_)) {
        error = "cannot read the file";
        return false;
    }

    cgltf_options options = {};
    options.type = cgltf_file_type_glb;
    cgltf_result result = cgltf_parse(&options, bytes_.data(), bytes_.size(), &data_);
    if (result == cgltf_result_success) {
        CopyMeshExtras(data_);
        result = cgltf_load_buffers(&options, data_, core::Narrow(path).c_str());
    }
    if (result == cgltf_result_success) {
        result = cgltf_validate(data_);
    }
    if (result != cgltf_result_success) {
        error = ResultName(result);
        return false;
    }

    for (cgltf_size i = 0; i < data_->extensions_required_count; ++i) {
        if (!IsSupportedExtension(data_->extensions_required[i])) {
            error = std::string("unsupported required extension ") +
                    data_->extensions_required[i];
            return false;
        }
    }

    nodes_.reserve(data_->nodes_count);
    for (cgltf_size i = 0; i < data_->nodes_count; ++i) {
        nodes_.push_back(ParseNodeExtras(data_->nodes[i].extras.data));
        if (nodes_.back().role == "root" && rootData_.Members().empty()) {
            rootData_ = ParseRootData(data_->nodes[i].extras.data);
        }
    }
    meshes_.reserve(data_->meshes_count);
    for (cgltf_size i = 0; i < data_->meshes_count; ++i) {
        meshes_.push_back(ParseMeshExtras(data_->meshes[i].extras.data));
    }
    materials_.reserve(data_->materials_count);
    for (cgltf_size i = 0; i < data_->materials_count; ++i) {
        materials_.push_back(ParseMaterialExtras(data_->materials[i].extras.data));
    }
    dds_ = DdsImages(*data_);
    isDds_.assign(data_->images_count, false);
    for (const int dds : dds_) {
        if (dds >= 0) {
            isDds_[static_cast<size_t>(dds)] = true;
        }
    }
    return true;
}

const cgltf_image* GltfDocument::Dds(const cgltf_image* image) const {
    const int dds = dds_[cgltf_image_index(data_, image)];
    return dds >= 0 ? &data_->images[dds] : nullptr;
}

bool GltfDocument::IsDds(const cgltf_image* image) const {
    return isDds_[cgltf_image_index(data_, image)];
}

std::vector<int> DdsImages(const cgltf_data& data) {
    std::vector<int> dds(data.images_count, -1);
    for (cgltf_size i = 0; i < data.textures_count; ++i) {
        const cgltf_texture& texture = data.textures[i];
        for (cgltf_size e = 0; texture.image && e < texture.extensions_count; ++e) {
            const cgltf_extension& extension = texture.extensions[e];
            core::JsonValue value;
            std::string error;
            if (!extension.name || std::strcmp(extension.name, kDdsExtension) != 0 ||
                !extension.data ||
                !core::ParseJson(extension.data, std::strlen(extension.data), value, error)) {
                continue;
            }
            const double source = value.NumberOr("source", -1.0);
            const size_t image = cgltf_image_index(&data, texture.image);
            if (source >= 0.0 && source < static_cast<double>(data.images_count) &&
                source == static_cast<double>(static_cast<int>(source)) &&
                static_cast<size_t>(source) != image && dds[image] < 0) {
                dds[image] = static_cast<int>(source);
            }
        }
    }
    return dds;
}

const NodeExtras& GltfDocument::Node(const cgltf_node* node) const {
    return nodes_[cgltf_node_index(data_, node)];
}

const MeshExtras& GltfDocument::Mesh(const cgltf_mesh* mesh) const {
    return meshes_[cgltf_mesh_index(data_, mesh)];
}

const MaterialExtras& GltfDocument::Material(const cgltf_material* material) const {
    return materials_[cgltf_material_index(data_, material)];
}

Mat4 GltfDocument::World(const cgltf_node* node) const {
    Mat4 world = {};
    cgltf_node_transform_world(node, world.m);
    return world;
}

Mat4 GltfDocument::Relative(const cgltf_node* ancestor, const cgltf_node* node) const {
    std::vector<const cgltf_node*> path;
    const cgltf_node* step = node;
    while (step && step != ancestor) {
        path.push_back(step);
        step = step->parent;
    }
    if (step != ancestor) {
        const Mat4 base = ancestor ? InverseAffine(World(ancestor)) : Identity();
        return GltfToGta(Multiply(base, World(node)));
    }
    Mat4 result = Identity();
    for (size_t i = path.size(); i-- > 0;) {
        Mat4 local = {};
        cgltf_node_transform_local(path[i], local.m);
        result = i + 1 == path.size() ? GltfToGta(local) : Multiply(result, GltfToGta(local));
    }
    return result;
}

Mat4 GltfDocument::Between(const cgltf_node* root, const cgltf_node* frameNode,
                           const Mat4& frameWorld, const cgltf_node* node,
                           const Mat4& world) const {
    const auto own = [&](const cgltf_node* source, const Mat4& transform) {
        if (!source) {
            return false;
        }
        const Mat4 stored = Relative(root, source);
        return std::memcmp(stored.m, transform.m, sizeof(stored.m)) == 0;
    };
    if (own(frameNode, frameWorld) && own(node, world)) {
        return Relative(frameNode, node);
    }
    return BakeInto(frameWorld, world);
}

GlbView GlbInBuffer(const uint8_t* data, size_t size) {
    constexpr size_t kHeaderSize = 12;
    uint32_t length = 0;
    if (!data || size < kHeaderSize || std::memcmp(data, "glTF", 4) != 0) {
        return {};
    }
    std::memcpy(&length, data + 8, sizeof(length));
    return length >= kHeaderSize && length <= size ? GlbView{data, length} : GlbView{};
}

std::string ImageTextureName(const cgltf_image* image) {
    if (image->name && image->name[0] != '\0') {
        return StripBlenderSuffix(image->name);
    }
    if (image->uri) {
        return UriTextureName(image->uri);
    }
    return {};
}

}  // namespace model
