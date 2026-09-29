#include "autotest/geometry_sets.h"

#include "game/addresses.h"
#include "game/rw_api.h"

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

// The attributes of one vertex as raw bytes.
struct VertexParts {
    std::string position;
    std::string normal;
    std::string uv;
    std::string colour;
    std::string night;
    std::string skin;

    std::string All() const {
        return position + "|" + normal + "|" + uv + "|" + colour + "|" + night + "|" + skin;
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
    std::vector<VertexParts> vertices(static_cast<size_t>(geometry->numVertices));
    for (int32_t v = 0; v < geometry->numVertices; ++v) {
        VertexParts& parts = vertices[static_cast<size_t>(v)];
        parts.position = Bytes(target.verts[v]);
        if (target.normals) {
            parts.normal = Bytes(target.normals[v]);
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
    std::vector<std::string> all;
    for (uint16_t m = 0; m < header->numMeshes; ++m) {
        const game::RpMesh& mesh = meshes[m];
        const std::string material = MaterialKey(mesh.material);
        draw = Hash64("mesh " + material + "\n", draw);
        shape = Hash64("mesh " + material + "\n", shape);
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
            shape = Hash64(TriangleKey(position, material) + "\n", shape);
        }
    }
    return Format("  meshes strips=%d count=%u draw=", strips ? 1 : 0, header->numMeshes) +
           HashText(draw) + " drawshape=" + HashText(shape) + " all=" + ListHash(all);
}

// The lengths of the normals, and each vertex position with its normal
// scaled to unit length and rounded to 1e-5, as a set: equal direction sets
// with other lengths mean the normals were only rescaled.
std::string NormalLine(const game::RpGeometry* geometry) {
    const game::RpMorphTarget& target = geometry->morphTarget[0];
    if (!target.normals) {
        return "  normals none";
    }
    constexpr double kGrid = 1e5;
    double shortest = 0.0;
    double longest = 0.0;
    std::set<std::string> directions;
    for (int32_t v = 0; v < geometry->numVertices; ++v) {
        const game::RwV3d& n = target.normals[v];
        const double length = std::sqrt(static_cast<double>(n.x) * n.x +
                                        static_cast<double>(n.y) * n.y +
                                        static_cast<double>(n.z) * n.z);
        shortest = v == 0 ? length : std::min(shortest, length);
        longest = v == 0 ? length : std::max(longest, length);
        const double scale = length > 0.0 ? kGrid / length : 0.0;
        directions.insert(Bytes(target.verts[v]) +
                          Format("%.0f,%.0f,%.0f", std::round(n.x * scale),
                                 std::round(n.y * scale), std::round(n.z * scale)));
    }
    return Format("  normals length=%.9g..%.9g dir=", shortest, longest) + SetHash(directions);
}

}  // namespace

Lines GeometrySetLines(const game::RpGeometry* geometry) {
    const std::vector<VertexParts> vertices = ReadVertices(geometry);
    std::set<std::string> all, positions, normals, uvs, colours, nights, skins;
    std::vector<std::string> keys;
    keys.reserve(vertices.size());
    for (const VertexParts& parts : vertices) {
        keys.push_back(parts.All());
        all.insert(keys.back());
        positions.insert(parts.position);
        normals.insert(parts.normal);
        uvs.insert(parts.uv);
        colours.insert(parts.colour);
        nights.insert(parts.night);
        skins.insert(parts.skin);
    }
    std::vector<std::string> triangles;
    std::vector<std::string> shapes;
    for (int32_t t = 0; t < geometry->numTriangles; ++t) {
        const game::RpTriangle& triangle = geometry->triangles[t];
        const std::string material = MaterialKey(geometry, triangle.matIndex);
        std::string full[3];
        std::string shape[3];
        for (size_t i = 0; i < 3; ++i) {
            const uint16_t index = triangle.vertIndex[i];
            const bool valid = index < keys.size();
            full[i] = valid ? keys[index] : "bad index";
            shape[i] = valid ? vertices[index].position : "bad index";
        }
        triangles.push_back(TriangleKey(full, material));
        shapes.push_back(TriangleKey(shape, material));
    }
    return {Format("  vertices distinct=%u all=", static_cast<unsigned>(all.size())) +
                SetHash(all) + " pos=" + SetHash(positions) + " nrm=" + SetHash(normals) +
                " uv=" + SetHash(uvs) + " col=" + SetHash(colours) + " night=" + SetHash(nights) +
                " skin=" + SetHash(skins),
            "  triangles all=" + ListHash(triangles) + " shape=" + ListHash(shapes),
            MeshLine(geometry, keys, vertices), NormalLine(geometry)};
}

}  // namespace autotest
