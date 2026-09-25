#include "converter/librw_shape.h"

#pragma warning(push, 3)
#include <rw.h>
#pragma warning(pop)

#include <algorithm>
#include <vector>

namespace {

// FNV-1a over a byte range, continuing from hash.
uint64_t HashBytes(uint64_t hash, const void* data, size_t size) {
    constexpr uint64_t kPrime = 0x100000001B3ull;
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; ++i) {
        hash = (hash ^ bytes[i]) * kPrime;
    }
    return hash;
}

constexpr uint64_t kHashSeed = 0xCBF29CE484222325ull;

// Per-vertex key over the attributes a morph target cannot change: texture
// coordinates and skin bone indices and weights.
std::vector<uint64_t> VertexKeys(const rw::Geometry* geometry, const rw::Skin* skin) {
    std::vector<uint64_t> keys(static_cast<size_t>(geometry->numVertices), kHashSeed);
    for (size_t i = 0; i < keys.size(); ++i) {
        if (geometry->numTexCoordSets > 0 && geometry->texCoords[0] != nullptr) {
            keys[i] = HashBytes(keys[i], &geometry->texCoords[0][i], sizeof(rw::TexCoords));
        }
        if (skin != nullptr) {
            keys[i] = HashBytes(keys[i], skin->indices + 4 * i, 4);
            keys[i] = HashBytes(keys[i], skin->weights + 4 * i, 4 * sizeof(float));
        }
    }
    return keys;
}

// Hashes that ignore vertex and triangle order: the sorted vertex keys, and
// the sorted triangles written as vertex keys, rotated to start at the
// smallest key so the winding is kept.
void HashUnordered(const rw::Geometry* geometry, const std::vector<uint64_t>& keys,
                   LibrwGeometryShape& shape) {
    std::vector<uint64_t> sorted = keys;
    std::sort(sorted.begin(), sorted.end());
    shape.vertexKeySetHash =
        HashBytes(kHashSeed, sorted.data(), sorted.size() * sizeof(uint64_t));
    std::vector<uint64_t> triangles;
    for (int32_t i = 0; geometry->triangles != nullptr && i < geometry->numTriangles; ++i) {
        const rw::Triangle& triangle = geometry->triangles[i];
        uint64_t corners[3] = {keys[triangle.v[0]], keys[triangle.v[1]], keys[triangle.v[2]]};
        std::rotate(corners, std::min_element(corners, corners + 3), corners + 3);
        uint64_t hash = HashBytes(kHashSeed, corners, sizeof(corners));
        triangles.push_back(HashBytes(hash, &triangle.matId, sizeof(triangle.matId)));
    }
    std::sort(triangles.begin(), triangles.end());
    shape.triangleSetHash =
        HashBytes(kHashSeed, triangles.data(), triangles.size() * sizeof(uint64_t));
}

LibrwGeometryShape DescribeGeometry(const rw::Geometry* geometry) {
    LibrwGeometryShape shape;
    shape.vertices = static_cast<uint32_t>(geometry->numVertices);
    shape.triangles = static_cast<uint32_t>(geometry->numTriangles);
    shape.materials = static_cast<uint32_t>(geometry->matList.numMaterials);
    const size_t vertices = static_cast<size_t>(geometry->numVertices);
    if (geometry->triangles != nullptr) {
        shape.triangleHash = HashBytes(kHashSeed, geometry->triangles,
                                       sizeof(rw::Triangle) * geometry->numTriangles);
    }
    if (geometry->numTexCoordSets > 0 && geometry->texCoords[0] != nullptr) {
        shape.texCoordHash =
            HashBytes(kHashSeed, geometry->texCoords[0], sizeof(rw::TexCoords) * vertices);
    }
    if (geometry->numMorphTargets > 0 && geometry->morphTargets[0].vertices != nullptr) {
        shape.positionHash = HashBytes(kHashSeed, geometry->morphTargets[0].vertices,
                                       sizeof(rw::V3d) * vertices);
    }
    const rw::Skin* skin = rw::Skin::get(geometry);
    shape.skinned = skin != nullptr;
    if (skin != nullptr) {
        shape.skinHash = HashBytes(kHashSeed, skin->indices, 4 * vertices);
        shape.skinHash = HashBytes(shape.skinHash, skin->weights, 4 * sizeof(float) * vertices);
    }
    HashUnordered(geometry, VertexKeys(geometry, skin), shape);
    return shape;
}

}

LibrwClumpShape DescribeClump(rw::Clump* clump) {
    LibrwClumpShape shape;
    for (rw::LLLink* link = clump->atomics.link.next; link != clump->atomics.end();
         link = link->next) {
        const rw::Atomic* atomic = rw::Atomic::fromClump(link);
        shape.atomics.push_back(atomic->geometry != nullptr ? DescribeGeometry(atomic->geometry)
                                                            : LibrwGeometryShape{});
    }
    return shape;
}
