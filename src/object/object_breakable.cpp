#include "object/object_breakable.h"

#include "core/json.h"
#include "model/colour_space.h"
#include "model/mesh_data.h"

#include <cstring>

namespace object {
namespace {

constexpr size_t kNameSize = 32;
constexpr uint32_t kPresent = 1;
constexpr size_t kMaxCount = 0xFFFF;

// BreakInfo_t as the plugin streams it: counts padded to 32 bits, each
// followed by pointers the reader replaces.
#pragma pack(push, 1)
struct BreakInfoStream {
    uint32_t positionRule;
    uint16_t vertices;
    uint16_t pad1;
    uint32_t vertexPointers[3];
    uint16_t triangles;
    uint16_t pad2;
    uint32_t trianglePointers[2];
    uint16_t materials;
    uint16_t pad3;
    uint32_t materialPointers[4];
};
#pragma pack(pop)
static_assert(sizeof(BreakInfoStream) == 52);

template <typename T>
void Append(std::vector<uint8_t>& out, const T& value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

void AppendName(std::vector<uint8_t>& out, const std::string& name) {
    char field[kNameSize] = {};
    std::strncpy(field, name.c_str(), kNameSize - 1);
    Append(out, field);
}

uint32_t PositionRule(const cgltf_node& node) {
    const char* json = node.extras.data;
    core::JsonValue root;
    std::string error;
    if (!json || !core::ParseJson(json, std::strlen(json), root, error)) {
        return 0;
    }
    const core::JsonValue* gtasa = root.Find("gtasa");
    const core::JsonValue* breakable = gtasa ? gtasa->Find("breakable") : nullptr;
    return breakable ? static_cast<uint32_t>(breakable->NumberOr("positionRule", 0.0)) : 0;
}

}  // namespace

std::vector<uint8_t> BuildBreakableStream(const model::GltfDocument& document,
                                          const DataNode& breakable, std::string& error) {
    const cgltf_node& node = *breakable.node;
    model::MeshData mesh;
    if (!node.mesh || !model::AppendMesh(document, node.mesh, breakable.world, mesh, error)) {
        error = error.empty() ? "breakable node without a mesh" : error;
        return {};
    }
    const size_t count = mesh.positions.size();
    if (count > kMaxCount || mesh.triangles.size() > kMaxCount ||
        mesh.materials.size() > kMaxCount) {
        error = "breakable mesh over 65535 vertices, triangles or materials";
        return {};
    }
    std::vector<uint8_t> out;
    Append(out, kPresent);
    BreakInfoStream info = {};
    info.positionRule = PositionRule(node);
    info.vertices = static_cast<uint16_t>(count);
    info.triangles = static_cast<uint16_t>(mesh.triangles.size());
    info.materials = static_cast<uint16_t>(mesh.materials.size());
    Append(out, info);
    for (const model::Vec3& position : mesh.positions) {
        Append(out, position);
    }
    for (size_t i = 0; i < count; ++i) {
        const float uv[2] = {mesh.uv0.empty() ? 0.0f : mesh.uv0[i * 2],
                             mesh.uv0.empty() ? 0.0f : mesh.uv0[i * 2 + 1]};
        Append(out, uv);
    }
    for (size_t i = 0; i < count; ++i) {
        const model::Color white = {255, 255, 255, 255};
        Append(out, mesh.colors.empty() ? white : mesh.colors[i]);
    }
    for (const model::Triangle& triangle : mesh.triangles) {
        for (const uint32_t vertex : triangle.vertices) {
            Append(out, static_cast<uint16_t>(vertex));
        }
    }
    for (const model::Triangle& triangle : mesh.triangles) {
        Append(out, static_cast<uint16_t>(triangle.material));
    }
    for (const cgltf_material* material : mesh.materials) {
        const cgltf_texture* texture =
            material ? material->pbr_metallic_roughness.base_color_texture.texture : nullptr;
        AppendName(out, texture && texture->image ? model::ImageTextureName(texture->image)
                                                  : std::string());
    }
    for (size_t i = 0; i < mesh.materials.size(); ++i) {
        AppendName(out, std::string());
    }
    // The fragment colour floats as stored, else the base colour as sRGB
    // bytes / 255 (format.md 9.2).
    for (const cgltf_material* material : mesh.materials) {
        const float* factor = material ? material->pbr_metallic_roughness.base_color_factor
                                       : nullptr;
        const model::MaterialExtras* extras = material ? &document.Material(material) : nullptr;
        for (int c = 0; c < 3; ++c) {
            const float value = extras && extras->hasBreakableColor ? extras->breakableColor[c]
                                : factor ? model::ToSrgb8(factor[c]) / 255.0f
                                         : 1.0f;
            Append(out, value);
        }
    }
    return out;
}

}  // namespace object
