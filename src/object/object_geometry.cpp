#include "object/object_geometry.h"

#include "core/json.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "model/geometry_builder.h"
#include "model/material_builder.h"
#include "model/mesh_data.h"
#include "model/uv_animations.h"

#include <cstring>
#include <utility>

namespace object {
namespace {

constexpr uint32_t kPipelineBuilding = 0x53F2009C;
constexpr uint32_t kPipelineBuildingDayNight = 0x53F20098;
constexpr uint32_t kPipelineVehicle = 0x53F2009A;
// The stock engine gives graffiti tag models' material 1 the tag alpha.
constexpr size_t kTagLayerIndex = 1;

uint32_t PipelineId(const std::string& name) {
    return name == "building"           ? kPipelineBuilding
           : name == "buildingDayNight" ? kPipelineBuildingDayNight
           : name == "vehicle"          ? kPipelineVehicle
                                        : 0;
}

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
        for (model::Triangle& triangle : mesh.triangles) {
            if (triangle.material == i) {
                triangle.material = kTagLayerIndex;
            } else if (triangle.material == kTagLayerIndex) {
                triangle.material = static_cast<uint32_t>(i);
            }
        }
        return;
    }
}

}  // namespace

bool BuildObjectGeometry(const model::GltfDocument& document, const std::vector<MeshNode>& meshes,
                         const model::Mat4& space, const std::vector<uint8_t>& effects,
                         const std::vector<uint8_t>& breakable, GeometryResult& result,
                         std::string& error) {
    model::MeshData mesh;
    for (const MeshNode& node : meshes) {
        const model::Mat4 bake = model::Multiply(space, node.world);
        if (!model::AppendMesh(document, node.node->mesh, bake, mesh, error)) {
            return false;
        }
    }
    model::WeldVertices(mesh);
    PlaceTagLayer(mesh);
    std::vector<model::MaterialSpec> specs;
    for (const cgltf_material* material : mesh.materials) {
        specs.push_back(model::DescribeMaterial(document, material));
        result.matFx = result.matFx || specs.back().envMap.present;
    }
    game::RpGeometry* geometry = model::CreateGeometry(mesh, specs, error);
    if (!geometry) {
        return false;
    }
    for (size_t i = 0; i < mesh.materials.size(); ++i) {
        game::RpMaterial* material = geometry->matList.materials[i];
        result.matFx = model::AttachUvAnimations(mesh.materials[i], material) || result.matFx;
    }
    if (!effects.empty()) {
        game::Read2dEffectPlugin(geometry, effects.data(), static_cast<uint32_t>(effects.size()));
    }
    if (!breakable.empty()) {
        game::ReadBreakablePlugin(geometry, breakable.data(),
                                  static_cast<uint32_t>(breakable.size()));
    }
    result.geometry = geometry;
    result.pipeline =
        meshes.empty() ? 0 : PipelineId(document.Mesh(meshes.front().node->mesh).pipeline);
    return true;
}

}  // namespace object
