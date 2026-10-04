#include "converter/verify/engine_state.h"

#include "converter/ascii_text.h"
#include "cutscene/clump_plan.h"
#include "model/gltf_document.h"
#include "model/mesh_data.h"
#include "object/object_tree.h"
#include "ped/ped_skeleton.h"
#include "ped/skin_stream.h"
#include "vehicle/hierarchy_plan.h"
#include "vehicle/vehicle_tree.h"

#include <cstring>

namespace verify {

namespace {

std::array<float, 12> FrameMatrix(const model::Mat4& local) {
    const float* m = local.m;
    return {m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10], m[12], m[13], m[14]};
}

// The bone ID of the HAnim PLG data: version, then the ID.
int BoneId(const std::vector<uint8_t>& hanim) {
    int32_t id = -1;
    if (hanim.size() >= 2 * sizeof(int32_t)) {
        std::memcpy(&id, hanim.data() + sizeof(int32_t), sizeof(id));
    }
    return id;
}

void AddFrames(const std::vector<model::FrameSpec>& frames, EngineClump& clump) {
    for (const model::FrameSpec& frame : frames) {
        EngineFrame added{frame.name, frame.parent};
        added.boneId = BoneId(frame.hanim);
        added.matrix = FrameMatrix(frame.local);
        clump.frames.push_back(added);
    }
}

std::string MaterialTexture(const cgltf_material* material) {
    const cgltf_texture* texture =
        material ? material->pbr_metallic_roughness.base_color_texture.texture : nullptr;
    return texture && texture->image ? ToLowerAscii(model::ImageTextureName(texture->image))
                                     : std::string();
}

// The UV sets the loader's geometry holds (model/geometry_builder.cpp).
void AddTexCoords(const model::MeshData& mesh, EngineGeometry& geometry) {
    std::vector<const std::vector<float>*> sets;
    if (!mesh.uv0.empty() || !mesh.uv1.empty() || !mesh.moreUvs.empty()) {
        sets.push_back(&mesh.uv0);
    }
    if (!mesh.uv1.empty() || !mesh.moreUvs.empty()) {
        sets.push_back(&mesh.uv1);
    }
    for (const std::vector<float>& uvs : mesh.moreUvs) {
        sets.push_back(&uvs);
    }
    for (const std::vector<float>* uvs : sets) {
        std::vector<std::array<float, 2>> set(mesh.positions.size());
        for (size_t v = 0; v < set.size() && !uvs->empty(); ++v) {
            set[v] = {(*uvs)[v * 2], (*uvs)[v * 2 + 1]};
        }
        geometry.texCoords.push_back(std::move(set));
    }
}

EngineGeometry LoaderGeometry(const model::MeshData& mesh) {
    EngineGeometry geometry;
    geometry.normals = mesh.normalsWanted && !mesh.normals.empty();
    for (size_t v = 0; v < mesh.positions.size(); ++v) {
        const model::Vec3& p = mesh.positions[v];
        geometry.positions.push_back({p.x, p.y, p.z});
        if (geometry.normals) {
            const model::Vec3& n = mesh.normals[v];
            geometry.normalVectors.push_back({n.x, n.y, n.z});
        }
    }
    AddTexCoords(mesh, geometry);
    for (const model::Color& c : mesh.colors) {
        geometry.prelight.push_back({c.r, c.g, c.b, c.a});
    }
    for (const model::Color& c : mesh.nightColors) {
        geometry.night.push_back({c.r, c.g, c.b, c.a});
    }
    const model::MeshHeaderPlan header = model::PlanMeshHeader(mesh);
    geometry.strips = header.strips;
    for (const model::MeshPart& part : header.meshes) {
        geometry.meshes.push_back({part.material, part.indices});
    }
    for (const cgltf_material* material : mesh.materials) {
        geometry.materials.push_back(MaterialTexture(material));
    }
    return geometry;
}

bool ParseSkinStream(const std::vector<uint8_t>& stream, size_t vertices,
                     EngineGeometry& geometry, std::string& error) {
    const formats::ParseStatus status = formats::ParseSkin(
        {stream.data(), stream.size()}, static_cast<uint32_t>(vertices), geometry.skin);
    if (!status.Ok()) {
        error = "the loader's skin data does not parse: " + status.message;
        return false;
    }
    geometry.skinned = true;
    return true;
}

bool AddAtomic(const model::GltfDocument& document, int frame,
               const std::vector<std::pair<const cgltf_node*, model::Mat4>>& sources,
               EngineClump& clump, std::string& error, model::MeshData* kept = nullptr) {
    model::MeshData mesh;
    for (const auto& [node, bake] : sources) {
        if (!model::AppendMesh(document, node->mesh, bake, mesh, error)) {
            return false;
        }
    }
    clump.atomics.push_back({frame, LoaderGeometry(mesh)});
    if (kept) {
        *kept = std::move(mesh);
    }
    return true;
}

bool PlanVehicle(const model::GltfDocument& document, const std::string& modelName,
                 const std::string& vehicleType, EngineClump& clump, std::string& error) {
    vehicle::VehicleClass vehicleClass = vehicle::VehicleClass::kAutomobile;
    vehicle::VehicleTree tree;
    vehicle::VehiclePlan plan;
    if (!vehicle::ClassFromManifest(vehicleType, vehicleClass)) {
        error = "unknown vehicleType " + vehicleType;
        return false;
    }
    if (!vehicle::BuildVehicleTree(document, vehicleClass, tree, error) ||
        !vehicle::PlanVehicle(document, tree, vehicleClass, modelName, plan, error)) {
        return false;
    }
    AddFrames(plan.frames, clump);
    for (const int frame : plan.collapsedFrames) {
        clump.frames[static_cast<size_t>(frame)].destroyed = true;
    }
    for (const int frame : plan.extraFrames) {
        clump.frames[static_cast<size_t>(frame)].detached = true;
    }
    for (const vehicle::AtomicPlan& atomic : plan.atomics) {
        std::vector<std::pair<const cgltf_node*, model::Mat4>> sources;
        for (const vehicle::MeshSource& source : atomic.sources) {
            sources.push_back({source.node, source.bake});
        }
        if (!AddAtomic(document, atomic.frame, sources, clump, error)) {
            return false;
        }
    }
    return true;
}

bool PlanPed(const model::GltfDocument& document, const std::string& modelName,
             EngineClump& clump, std::string& error) {
    ped::SkeletonPlan plan;
    model::MeshData mesh;
    std::vector<uint8_t> stream;
    if (!ped::PlanSkeleton(document, modelName, plan, error)) {
        return false;
    }
    AddFrames(plan.frames, clump);
    return AddAtomic(document, plan.atomicFrame, {{plan.meshNode, model::Identity()}}, clump,
                     error, &mesh) &&
           ped::SkinStream(mesh, plan.boneOfJoint, plan.inverseBinds, plan.inverseBindWords,
                           stream, error) &&
           ParseSkinStream(stream, mesh.positions.size(), clump.atomics.back().geometry, error);
}

bool PlanNamedClump(const model::GltfDocument& document, EngineClump& clump,
                    std::string& error) {
    cutscene::ClumpPlan plan;
    if (!cutscene::PlanClump(document, plan, error)) {
        return false;
    }
    AddFrames(plan.frames, clump);
    std::vector<uint8_t> boneOfJoint;
    for (size_t j = 0; j < plan.inverseBinds.size(); ++j) {
        boneOfJoint.push_back(static_cast<uint8_t>(j));
    }
    for (const cutscene::AtomicPlan& atomic : plan.atomics) {
        model::MeshData mesh;
        std::vector<uint8_t> stream;
        if (!AddAtomic(document, atomic.frame, {{atomic.node, atomic.bake}}, clump, error,
                       &mesh)) {
            return false;
        }
        if (atomic.skinned &&
            (!ped::SkinStream(mesh, boneOfJoint, plan.inverseBinds, plan.inverseBindWords,
                              stream, error) ||
             !ParseSkinStream(stream, mesh.positions.size(), clump.atomics.back().geometry,
                              error))) {
            return false;
        }
    }
    return true;
}

// The model's atomic and the damaged one, each mesh baked by its transform
// relative to the root (object/object_loader.cpp PlanAtomics); clumps get one
// atomic per mesh node, baked into its frame (PlanClumpParts).
bool PlanObject(const model::GltfDocument& document, LoaderLayout layout,
                const std::string& modelName, EngineClump& clump, std::string& error) {
    const object::ModelKind kind = layout == LoaderLayout::kAtomicObject
                                       ? object::ModelKind::kAtomic
                                       : (layout == LoaderLayout::kWeapon
                                              ? object::ModelKind::kWeapon
                                              : object::ModelKind::kClump);
    object::ObjectTree tree;
    if (!object::BuildObjectTree(document, kind, modelName, tree, error)) {
        return false;
    }
    if (kind == object::ModelKind::kAtomic) {
        clump.frames = {{"", -1, {}}, {"_dam", 0, {}}};
        for (const int owner : {0, 1}) {
            std::vector<std::pair<const cgltf_node*, model::Mat4>> sources;
            for (const object::MeshNode& mesh : tree.meshes) {
                if ((mesh.owner == 1 ? 1 : 0) == owner) {
                    sources.push_back({mesh.node, mesh.world});
                }
            }
            if (!sources.empty() && !AddAtomic(document, owner, sources, clump, error)) {
                return false;
            }
        }
        return true;
    }
    std::vector<model::FrameSpec> frames;
    std::vector<model::RigidNode> rigid;
    const std::vector<model::Mat4> worlds = object::PlanClumpFrames(
        document, tree, layout == LoaderLayout::kAnimatedObject, frames, rigid);
    AddFrames(frames, clump);
    for (const object::MeshNode& mesh : tree.meshes) {
        const model::Mat4 bake =
            model::BakeInto(worlds[static_cast<size_t>(mesh.owner)], mesh.world);
        if (!AddAtomic(document, mesh.owner, {{mesh.node, bake}}, clump, error)) {
            return false;
        }
    }
    return true;
}

EngineGeometry DffGeometry(const convert::SourceGeometry& source) {
    EngineGeometry geometry;
    geometry.normals = (source.format & convert::kGeometryNormals) != 0;
    for (size_t v = 0; v < source.positions.size(); ++v) {
        const formats::Vec3& p = source.positions[v];
        geometry.positions.push_back({p.x, p.y, p.z});
        if (geometry.normals && v < source.normals.size()) {
            const formats::Vec3& n = source.normals[v];
            geometry.normalVectors.push_back({n.x, n.y, n.z});
        }
    }
    for (int set = 0; set < source.texCoordSets; ++set) {
        std::vector<std::array<float, 2>> uvs;
        for (const formats::Vec2& uv : source.texCoords[static_cast<size_t>(set)]) {
            uvs.push_back({uv.x, uv.y});
        }
        geometry.texCoords.push_back(std::move(uvs));
    }
    if ((source.format & convert::kGeometryPrelit) != 0) {
        for (const formats::Rgba& c : source.prelight) {
            geometry.prelight.push_back({c.r, c.g, c.b, c.a});
        }
    }
    for (const formats::Rgba& c : source.night.colours) {
        geometry.night.push_back({c.r, c.g, c.b, c.a});
    }
    geometry.strips = source.stripMeshes;
    for (const convert::SourceMesh& mesh : source.meshes) {
        geometry.meshes.push_back({mesh.material, {mesh.indices.begin(), mesh.indices.end()}});
    }
    for (const convert::SourceMaterial& material : source.materials) {
        geometry.materials.push_back(material.textured ? ToLowerAscii(material.texture) : "");
    }
    geometry.skinned = source.hasSkin;
    geometry.skin = source.skin;
    return geometry;
}

}

EngineClump DffEngineClump(const convert::SourceModel& model) {
    EngineClump clump;
    for (const convert::SourceFrame& frame : model.frames) {
        EngineFrame added{frame.name, frame.parent};
        added.boneId = frame.hasHAnim ? frame.hanim.id : -1;
        added.matrix = frame.matrix;
        clump.frames.push_back(added);
    }
    for (const convert::SourceAtomic& atomic : model.atomics) {
        if (atomic.geometry >= 0 &&
            static_cast<size_t>(atomic.geometry) < model.geometries.size()) {
            clump.atomics.push_back(
                {atomic.frame, DffGeometry(model.geometries[static_cast<size_t>(atomic.geometry)])});
        }
    }
    return clump;
}

bool LoaderEngineClump(const std::filesystem::path& glbPath, LoaderLayout layout,
                       const std::string& modelName, const std::string& vehicleType,
                       EngineClump& clump, std::string& error) {
    model::GltfDocument document;
    if (!document.Load(glbPath.wstring(), error)) {
        return false;
    }
    // A skinned clump object is laid out as a clump loaded by name.
    if ((layout == LoaderLayout::kClumpObject || layout == LoaderLayout::kAnimatedObject) &&
        document.data().skins_count > 0) {
        layout = LoaderLayout::kNamedClump;
    }
    switch (layout) {
    case LoaderLayout::kVehicle:
        return PlanVehicle(document, modelName, vehicleType, clump, error);
    case LoaderLayout::kPed:
        return PlanPed(document, modelName, clump, error);
    case LoaderLayout::kNamedClump:
        return PlanNamedClump(document, clump, error);
    default:
        return PlanObject(document, layout, modelName, clump, error);
    }
}

}
