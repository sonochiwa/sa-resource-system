#include "object/object_geometry.h"

#include "core/json.h"
#include "model/material_builder.h"
#include "model/mesh_data.h"
#include "model/uv_animations.h"

#include <cstring>
#include <utility>

namespace object {
namespace {

// The stock engine gives graffiti tag models' material 1 the tag alpha.
constexpr size_t kTagLayerIndex = 1;

bool IsTagLayer(const cgltf_material* material) {
    const char* json = material ? material->extras.data : nullptr;
    core::JsonValue root;
    std::string error;
    if (!json || !core::ParseJson(json, std::strlen(json), root, error)) {
        return false;
    }
    const core::JsonValue* gtasa = root.Find("gtasa");
    return gtasa && gtasa->BoolOr("tagLayer", false);
}

// Moves the tag layer material to index 1 and renumbers the triangles.
void PlaceTagLayer(model::MeshData& mesh) {
    for (size_t i = 0; i < mesh.materials.size(); ++i) {
        if (!IsTagLayer(mesh.materials[i]) || i == kTagLayerIndex ||
            mesh.materials.size() <= kTagLayerIndex) {
            continue;
        }
        std::swap(mesh.materials[i], mesh.materials[kTagLayerIndex]);
        const auto swapped = [i](uint32_t& material) {
            if (material == i) {
                material = kTagLayerIndex;
            } else if (material == kTagLayerIndex) {
                material = static_cast<uint32_t>(i);
            }
        };
        for (model::Triangle& triangle : mesh.triangles) {
            swapped(triangle.material);
        }
        for (model::MeshPart& part : mesh.parts) {
            swapped(part.material);
        }
        return;
    }
}

}  // namespace

bool PlanObjectGeometry(const model::GltfDocument& document, const std::vector<MeshNode>& meshes,
                        const model::Mat4& space, std::vector<uint8_t> effects,
                        std::vector<uint8_t> breakable, model::AtomicRecord& atomic,
                        std::string& error) {
    model::GeometryRecord& geometry = atomic.geometry;
    model::MeshData& mesh = geometry.mesh;
    for (const MeshNode& node : meshes) {
        const model::Mat4 bake = model::Multiply(space, node.world);
        if (!model::AppendMesh(document, node.node->mesh, bake, mesh, error)) {
            return false;
        }
    }
    PlaceTagLayer(mesh);
    for (size_t i = 0; i < mesh.materials.size(); ++i) {
        geometry.materials.push_back(model::DescribeMaterial(document, mesh.materials[i]));
        atomic.matFx = atomic.matFx || model::NeedsMatFx(geometry.materials.back());
        model::UvAnimationSlots slots = model::UvAnimationStreams(mesh.materials[i]);
        if (!slots.empty()) {
            geometry.uvAnimations.resize(i + 1);
            geometry.uvAnimations[i] = std::move(slots);
        }
    }
    model::StripGltfLinks(mesh);
    geometry.effects = std::move(effects);
    geometry.breakable = std::move(breakable);
    atomic.pipeline = meshes.empty() ? 0 : document.Mesh(meshes.front().node->mesh).pipeline;
    return true;
}

}  // namespace object
