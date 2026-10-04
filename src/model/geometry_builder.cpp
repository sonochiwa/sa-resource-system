#include "model/geometry_builder.h"

#include "game/game_api.h"
#include "game/rw_api.h"
#include "model/tangents.h"
#include "render/geometry_table.h"

#include <cstring>
#include <utility>
#include <vector>

namespace model {
namespace {

constexpr size_t kMaxVertices = 65535;
// Night colour plugin stream: a non-zero word, then one RGBA per vertex.
constexpr uint32_t kNightColourPresent = 1;
// rpMESHHEADERTRISTRIP.
constexpr uint32_t kBinMeshTriStrip = 1;

uint32_t GeometryFormat(const MeshData& mesh, const std::vector<MaterialSpec>& materials,
                        bool strips) {
    uint32_t flags = game::kGeometryPositions | (strips ? game::kGeometryTriStrip : 0);
    if (!mesh.normals.empty() && mesh.normalsWanted) {
        flags |= game::kGeometryNormals;
    }
    if (mesh.lit) {
        flags |= game::kGeometryLight;
    }
    if (!mesh.colors.empty()) {
        flags |= game::kGeometryPrelit;
    }
    uint32_t texCoordSets = 0;
    if (!mesh.moreUvs.empty()) {
        flags |= game::kGeometryTextured2;
        texCoordSets = static_cast<uint32_t>(2 + mesh.moreUvs.size());
    } else if (!mesh.uv1.empty()) {
        flags |= game::kGeometryTextured2;
        texCoordSets = 2;
    } else if (!mesh.uv0.empty()) {
        flags |= game::kGeometryTextured;
        texCoordSets = 1;
    }
    for (const MaterialSpec& spec : materials) {
        const game::RwRGBA& c = spec.color;
        if (c.red != 255 || c.green != 255 || c.blue != 255 || c.alpha != 255) {
            flags |= game::kGeometryModulateMaterialColor;
        }
    }
    return flags | (texCoordSets << 16);
}

void CopyVertices(const MeshData& mesh, game::RpGeometry* geometry) {
    game::RpMorphTarget& target = geometry->morphTarget[0];
    const size_t count = mesh.positions.size();
    std::memcpy(target.verts, mesh.positions.data(), count * sizeof(game::RwV3d));
    if (target.normals && !mesh.normals.empty()) {
        std::memcpy(target.normals, mesh.normals.data(), count * sizeof(game::RwV3d));
    }
    if (geometry->preLitLum) {
        std::memcpy(geometry->preLitLum, mesh.colors.data(), count * sizeof(game::RwRGBA));
    }
    std::vector<const std::vector<float>*> sets = {&mesh.uv0, &mesh.uv1};
    for (const std::vector<float>& uvs : mesh.moreUvs) {
        sets.push_back(&uvs);
    }
    for (int set = 0; set < geometry->numTexCoordSets && static_cast<size_t>(set) < sets.size();
         ++set) {
        const std::vector<float>& uvs = *sets[static_cast<size_t>(set)];
        if (uvs.empty()) {
            std::memset(geometry->texCoords[set], 0, count * sizeof(game::RwTexCoords));
        } else {
            std::memcpy(geometry->texCoords[set], uvs.data(), count * sizeof(game::RwTexCoords));
        }
    }
    for (size_t i = 0; i < mesh.triangles.size(); ++i) {
        game::RpTriangle& triangle = geometry->triangles[i];
        for (int corner = 0; corner < 3; ++corner) {
            triangle.vertIndex[corner] = static_cast<uint16_t>(mesh.triangles[i].vertices[corner]);
        }
        triangle.matIndex = static_cast<uint16_t>(mesh.triangles[i].material);
    }
}

bool AppendMaterials(const std::vector<MaterialSpec>& materials, game::RpGeometry* geometry) {
    for (const MaterialSpec& spec : materials) {
        game::RpMaterial* material = CreateMaterial(spec);
        if (!material) {
            return false;
        }
        const int32_t index = game::RpMaterialListAppendMaterial(&geometry->matList, material);
        game::RpMaterialDestroy(material);
        if (index < 0) {
            return false;
        }
    }
    return true;
}

// The UV set of the first normal map among the materials, or -1 without one.
int NormalMapUvSet(const std::vector<MaterialSpec>& materials) {
    for (const MaterialSpec& spec : materials) {
        if (spec.pbr.present && !spec.pbr.normal.name.empty()) {
            return spec.pbr.normal.texCoord;
        }
    }
    return -1;
}

template <typename T>
void Append(std::vector<uint8_t>& out, T value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

// The Bin Mesh PLG data of the planned meshes: flags (1 for strips), mesh
// count and index count, then per mesh its index count, material index and
// indices, all 32-bit, as a DFF stores them.
std::vector<uint8_t> BinMeshStream(const MeshHeaderPlan& plan) {
    uint32_t indices = 0;
    for (const MeshPart& part : plan.meshes) {
        indices += static_cast<uint32_t>(part.indices.size());
    }
    std::vector<uint8_t> stream;
    Append(stream, plan.strips ? kBinMeshTriStrip : 0u);
    Append(stream, static_cast<uint32_t>(plan.meshes.size()));
    Append(stream, indices);
    for (const MeshPart& part : plan.meshes) {
        Append(stream, static_cast<uint32_t>(part.indices.size()));
        Append(stream, part.material);
        for (const uint32_t index : part.indices) {
            Append(stream, index);
        }
    }
    return stream;
}

void AttachNightColours(const MeshData& mesh, game::RpGeometry* geometry) {
    std::vector<uint8_t> stream(sizeof(uint32_t) + mesh.nightColors.size() * sizeof(Color));
    std::memcpy(stream.data(), &kNightColourPresent, sizeof(uint32_t));
    std::memcpy(stream.data() + sizeof(uint32_t), mesh.nightColors.data(),
                mesh.nightColors.size() * sizeof(Color));
    game::ReadNightColourPlugin(geometry, stream.data(), static_cast<uint32_t>(stream.size()));
}

}  // namespace

game::RpGeometry* CreateGeometry(const MeshData& mesh, const std::vector<MaterialSpec>& materials,
                                 std::string& error) {
    if (mesh.positions.empty() || mesh.triangles.empty()) {
        error = "empty mesh";
        return nullptr;
    }
    if (mesh.positions.size() > kMaxVertices) {
        error = "more than 65535 vertices";
        return nullptr;
    }

    const MeshHeaderPlan header = PlanMeshHeader(mesh);
    game::RpGeometry* geometry = game::RpGeometryCreate(
        static_cast<int32_t>(mesh.positions.size()), static_cast<int32_t>(mesh.triangles.size()),
        GeometryFormat(mesh, materials, header.strips));
    if (!geometry) {
        error = "RpGeometryCreate failed";
        return nullptr;
    }
    game::RpGeometryLock(geometry, game::kGeometryLockAll);
    CopyVertices(mesh, geometry);
    if (!AppendMaterials(materials, geometry)) {
        game::RpGeometryDestroy(geometry);
        error = "material creation failed";
        return nullptr;
    }
    // The meshes go in as a DFF's Bin Mesh PLG data, read by the engine's own
    // reader; RpGeometryUnlock (0x74C800) then keeps them, as it builds sorted
    // meshes from the triangles only for a geometry without a mesh header.
    if (!header.meshes.empty()) {
        const std::vector<uint8_t> stream = BinMeshStream(header);
        game::ReadBinMeshPlugin(geometry, stream.data(), static_cast<uint32_t>(stream.size()));
        if (!geometry->mesh) {
            game::RpGeometryDestroy(geometry);
            error = "the Bin Mesh PLG reader rejected the meshes";
            return nullptr;
        }
    }

    game::RwSphere sphere = {};
    game::RpMorphTargetCalcBoundingSphere(&geometry->morphTarget[0], &sphere);
    geometry->morphTarget[0].boundingSphere = sphere;
    game::RpGeometryUnlock(geometry);

    // The game reads night colours of geometry without prelight too (the day
    // colours then stay unset), as some world object DFFs have them.
    if (!mesh.nightColors.empty()) {
        AttachNightColours(mesh, geometry);
    }
    const int uvSet = NormalMapUvSet(materials);
    if (uvSet >= 0) {
        std::vector<Tangent> tangents = MeshTangents(mesh, uvSet);
        if (!tangents.empty()) {
            render::AttachTangents(geometry, std::move(tangents));
        }
    }
    return geometry;
}

}  // namespace model
