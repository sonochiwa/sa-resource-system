#include "autotest/geometry_sets.h"

#include "game/addresses.h"
#include "game/rw_api.h"
#include "model/transform.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace autotest {
namespace {

// rpMESHHEADERTRISTRIP.
constexpr uint32_t kMeshTriStrip = 0x01;
// RwRaster::format (the RW raster format >> 8) without the mipmap flags:
// 1555, 4444 and 8888 hold alpha.
constexpr uint8_t kRasterPixelFormat = 0x0F;
constexpr uint8_t kRaster1555 = 0x01;
constexpr uint8_t kRaster4444 = 0x03;
constexpr uint8_t kRaster8888 = 0x05;

// The attributes of one vertex as raw bytes; unitNormal is the normal as
// the glb loader normalizes it (model::TransformNormal with no transform).
struct VertexParts {
    std::string position;
    std::string normal;
    std::string unitNormal;
    std::string uv;
    std::string colour;
    std::string night;
    std::string skin;

    std::string All() const {
        return position + "|" + normal + "|" + uv + "|" + colour + "|" + night + "|" + skin;
    }

    std::string AllUnit() const {
        return position + "|" + unitNormal + "|" + uv + "|" + colour + "|" + night + "|" + skin;
    }
};

template <typename T>
std::string Bytes(const T& value) {
    return std::string(reinterpret_cast<const char*>(&value), sizeof(T));
}

const game::RwRGBA* NightColours(const game::RpGeometry* geometry) {
    const auto offset = *reinterpret_cast<const int32_t*>(game::kNightColourPluginOffset);
    if (offset <= 0) {
        return nullptr;
    }
    const game::RwRGBA* colours = nullptr;
    std::memcpy(&colours, reinterpret_cast<const uint8_t*>(geometry) + offset, sizeof(colours));
    return colours;
}

// The influences of a vertex per bone, zero weights left out, in bone order:
// linear skinning sums weight * bone matrix, so slot order, a bone listed
// twice and a zero weight do not change the skinned vertex.
std::string SkinBytes(const game::RpSkin* skin, int32_t vertex) {
    if (!skin) {
        return std::string();
    }
    const uint32_t packed = skin->vertexBoneIndices[vertex];
    const game::RwMatrixWeights& w = skin->vertexBoneWeights[vertex];
    const float weights[4] = {w.w0, w.w1, w.w2, w.w3};
    std::map<uint8_t, double> perBone;
    for (int i = 0; i < 4; ++i) {
        if (weights[i] != 0.0f) {
            perBone[static_cast<uint8_t>((packed >> (8 * i)) & 0xFF)] += weights[i];
        }
    }
    std::string bytes;
    for (const auto& [bone, weight] : perBone) {
        bytes += Bytes(bone) + Bytes(static_cast<float>(weight));
    }
    return bytes;
}

std::vector<VertexParts> ReadVertices(const game::RpGeometry* geometry) {
    const game::RpMorphTarget& target = geometry->morphTarget[0];
    const game::RwRGBA* night = NightColours(geometry);
    const game::RpSkin* skin = game::RpSkinGeometryGetSkin(geometry);
    const model::Mat4 identity = model::Identity();
    std::vector<VertexParts> vertices(static_cast<size_t>(geometry->numVertices));
    for (int32_t v = 0; v < geometry->numVertices; ++v) {
        VertexParts& parts = vertices[static_cast<size_t>(v)];
        parts.position = Bytes(target.verts[v]);
        if (target.normals) {
            const game::RwV3d& n = target.normals[v];
            parts.normal = Bytes(n);
            const model::Vec3 unit = model::TransformNormal(identity, {n.x, n.y, n.z});
            parts.unitNormal = Bytes(game::RwV3d{unit.x, unit.y, unit.z});
        }
        for (int32_t set = 0; set < geometry->numTexCoordSets; ++set) {
            parts.uv += Bytes(geometry->texCoords[set][v]);
        }
        if (geometry->preLitLum) {
            parts.colour = Bytes(geometry->preLitLum[v]);
        }
        if (night) {
            parts.night = Bytes(night[v]);
        }
        parts.skin = SkinBytes(skin, v);
    }
    return vertices;
}

std::string SetHash(const std::set<std::string>& values) {
    uint64_t hash = Hash64(std::string());
    for (const std::string& value : values) {
        hash = Hash64(value + '\n', hash);
    }
    return HashText(hash);
}

std::string ListHash(std::vector<std::string>& values) {
    std::sort(values.begin(), values.end());
    uint64_t hash = Hash64(std::string());
    for (const std::string& value : values) {
        hash = Hash64(value + '\n', hash);
    }
    return HashText(hash);
}

std::string MaterialKey(const game::RpMaterial* material) {
    if (!material) {
        return "no material";
    }
    const game::RwRGBA& c = material->color;
    return Format("%s %u,%u,%u,%u", material->texture ? material->texture->name : "-", c.red,
                  c.green, c.blue, c.alpha);
}

std::string MaterialKey(const game::RpGeometry* geometry, uint16_t slot) {
    return MaterialKey(slot < geometry->matList.numMaterials ? geometry->matList.materials[slot]
                                                             : nullptr);
}

// A material RW draws with alpha blending: its colour is not opaque or its
// texture's raster holds alpha.
bool IsBlended(const game::RpMaterial* material) {
    if (!material) {
        return false;
    }
    if (material->color.alpha != 0xFF) {
        return true;
    }
    const game::RwRaster* raster = material->texture ? material->texture->raster : nullptr;
    const uint8_t format = raster ? raster->format & kRasterPixelFormat : 0;
    return format == kRaster1555 || format == kRaster4444 || format == kRaster8888;
}

// The corners from the smallest on, in winding order.
std::string TriangleKey(const std::string (&corners)[3], const std::string& material) {
    const size_t first = static_cast<size_t>(
        std::min_element(std::begin(corners), std::end(corners)) - std::begin(corners));
    std::string key = material;
    for (size_t i = 0; i < 3; ++i) {
        key += "#" + corners[(first + i) % 3];
    }
    return key;
}

// The triangles the pipelines draw, from the mesh header, in draw order:
// lists by threes, strips with alternating winding and without their
// degenerate (joining) triangles.
std::string MeshLine(const game::RpGeometry* geometry, const std::vector<std::string>& keys,
                     const std::vector<VertexParts>& vertices) {
    const auto* header = static_cast<const game::RpMeshHeader*>(geometry->mesh);
    if (!header) {
        return "  meshes none";
    }
    const bool strips = (header->flags & kMeshTriStrip) != 0;
    const auto* meshes = reinterpret_cast<const game::RpMesh*>(
        reinterpret_cast<const uint8_t*>(header + 1) + header->firstMeshOffset);
    uint64_t draw = Hash64(std::string());
    uint64_t shape = draw;
    uint64_t order = draw;
    uint64_t blendedShape = draw;
    uint32_t blended = 0;
    std::vector<std::string> all;
    for (uint16_t m = 0; m < header->numMeshes; ++m) {
        const game::RpMesh& mesh = meshes[m];
        const std::string material = MaterialKey(mesh.material);
        const bool blend = IsBlended(mesh.material);
        blended += blend ? 1 : 0;
        draw = Hash64("mesh " + material + "\n", draw);
        shape = Hash64("mesh " + material + "\n", shape);
        order = Hash64(material + "\n", order);
        const uint32_t count = strips ? (mesh.numIndices < 3 ? 0 : mesh.numIndices - 2)
                                      : mesh.numIndices / 3;
        for (uint32_t i = 0; i < count; ++i) {
            uint16_t corner[3];
            for (uint32_t c = 0; c < 3; ++c) {
                corner[c] = mesh.indices[strips ? i + c : i * 3 + c];
            }
            if (strips && (i & 1) != 0) {
                std::swap(corner[1], corner[2]);
            }
            if (strips && (corner[0] == corner[1] || corner[1] == corner[2] ||
                           corner[0] == corner[2])) {
                continue;
            }
            std::string full[3];
            std::string position[3];
            for (size_t c = 0; c < 3; ++c) {
                const bool valid = corner[c] < keys.size();
                full[c] = valid ? keys[corner[c]] : "bad index";
                position[c] = valid ? vertices[corner[c]].position : "bad index";
            }
            all.push_back(TriangleKey(full, material));
            draw = Hash64(all.back() + "\n", draw);
            const std::string placed = TriangleKey(position, material) + "\n";
            shape = Hash64(placed, shape);
            if (blend) {
                blendedShape = Hash64(placed, blendedShape);
            }
        }
    }
    return Format("  meshes strips=%d count=%u order=", strips ? 1 : 0, header->numMeshes) +
           HashText(order) + " draw=" + HashText(draw) + " drawshape=" + HashText(shape) +
           Format(" blended=%u blendedshape=", blended) + HashText(blendedShape) +
           " all=" + ListHash(all);
}

// The shortest and longest normal.
std::string NormalLine(const game::RpGeometry* geometry) {
    const game::RpMorphTarget& target = geometry->morphTarget[0];
    if (!target.normals) {
        return "  normals none";
    }
    double shortest = 0.0;
    double longest = 0.0;
    for (int32_t v = 0; v < geometry->numVertices; ++v) {
        const game::RwV3d& n = target.normals[v];
        const double length = std::sqrt(static_cast<double>(n.x) * n.x +
                                        static_cast<double>(n.y) * n.y +
                                        static_cast<double>(n.z) * n.z);
        shortest = v == 0 ? length : std::min(shortest, length);
        longest = v == 0 ? length : std::max(longest, length);
    }
    return Format("  normals length=%.9g..%.9g", shortest, longest);
}

}  // namespace

Lines GeometrySetLines(const game::RpGeometry* geometry) {
    const std::vector<VertexParts> vertices = ReadVertices(geometry);
    std::set<std::string> all, allUnit, positions, normals, unitNormals, uvs, colours, nights,
        skins;
    std::vector<std::string> keys;
    std::vector<std::string> unitKeys;
    keys.reserve(vertices.size());
    unitKeys.reserve(vertices.size());
    for (const VertexParts& parts : vertices) {
        keys.push_back(parts.All());
        unitKeys.push_back(parts.AllUnit());
        all.insert(keys.back());
        allUnit.insert(unitKeys.back());
        positions.insert(parts.position);
        normals.insert(parts.position + parts.normal);
        unitNormals.insert(parts.position + parts.unitNormal);
        uvs.insert(parts.uv);
        colours.insert(parts.colour);
        nights.insert(parts.night);
        skins.insert(parts.skin);
    }
    std::vector<std::string> triangles;
    std::vector<std::string> unitTriangles;
    std::vector<std::string> shapes;
    for (int32_t t = 0; t < geometry->numTriangles; ++t) {
        const game::RpTriangle& triangle = geometry->triangles[t];
        const std::string material = MaterialKey(geometry, triangle.matIndex);
        std::string full[3];
        std::string unit[3];
        std::string shape[3];
        for (size_t i = 0; i < 3; ++i) {
            const uint16_t index = triangle.vertIndex[i];
            const bool valid = index < keys.size();
            full[i] = valid ? keys[index] : "bad index";
            unit[i] = valid ? unitKeys[index] : "bad index";
            shape[i] = valid ? vertices[index].position : "bad index";
        }
        triangles.push_back(TriangleKey(full, material));
        unitTriangles.push_back(TriangleKey(unit, material));
        shapes.push_back(TriangleKey(shape, material));
    }
    return {Format("  vertices distinct=%u unitdistinct=%u all=", static_cast<unsigned>(all.size()),
                   static_cast<unsigned>(allUnit.size())) +
                SetHash(all) + " allunit=" + SetHash(allUnit) + " pos=" + SetHash(positions) +
                " nrm=" + SetHash(normals) + " nrmunit=" + SetHash(unitNormals) +
                " uv=" + SetHash(uvs) + " col=" + SetHash(colours) + " night=" + SetHash(nights) +
                " skin=" + SetHash(skins),
            "  triangles all=" + ListHash(triangles) + " allunit=" + ListHash(unitTriangles) +
                " shape=" + ListHash(shapes),
            MeshLine(geometry, keys, vertices), NormalLine(geometry)};
}

}  // namespace autotest
