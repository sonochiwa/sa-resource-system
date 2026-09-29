#include "autotest/collision_dump.h"

#include "game/debug_addresses.h"

#include <cstring>

namespace autotest {
namespace {

// CCollisionData, 0x30 bytes.
struct CollisionData {
    uint16_t numSpheres;
    uint16_t numBoxes;
    uint16_t numTriangles;
    uint8_t numLines;
    uint8_t flags;
    const uint8_t* spheres;
    const uint8_t* boxes;
    const uint8_t* lines;
    const int16_t* vertices;
    const uint8_t* triangles;
    const uint8_t* trianglePlanes;
    uint32_t numShadowTriangles;
    uint32_t numShadowVertices;
    const int16_t* shadowVertices;
    const uint8_t* shadowTriangles;
};
static_assert(sizeof(CollisionData) == 0x30);

// CColSphere: centre, radius, then material, piece, lighting and a fourth
// surface byte. CColBox: min, max and the same four bytes.
constexpr size_t kSphereSize = 20;
constexpr size_t kBoxSize = 28;
// CColTriangle: three uint16 corners, material, lighting.
constexpr size_t kTriangleSize = 8;
constexpr uint8_t kFlagShadowInfo = 0x04;

float FloatAt(const uint8_t* bytes, size_t offset) {
    float value = 0.0f;
    std::memcpy(&value, bytes + offset, sizeof(value));
    return value;
}

game::RwV3d VectorAt(const uint8_t* bytes, size_t offset) {
    return {FloatAt(bytes, offset), FloatAt(bytes, offset + 4), FloatAt(bytes, offset + 8)};
}

std::string Surface(const uint8_t* surface) {
    return Format("surf=%u,%u,%u,%u", surface[0], surface[1], surface[2], surface[3]);
}

Lines ShapeLines(const CollisionData& data) {
    Lines lines;
    for (uint16_t i = 0; i < data.numSpheres; ++i) {
        const uint8_t* sphere = data.spheres + i * kSphereSize;
        lines.push_back("col sphere " + ExactVector(VectorAt(sphere, 0)) + " r=" +
                        Exact(FloatAt(sphere, 12)) + " " + Surface(sphere + 16));
    }
    for (uint16_t i = 0; i < data.numBoxes; ++i) {
        const uint8_t* box = data.boxes + i * kBoxSize;
        lines.push_back("col box " + ExactVector(VectorAt(box, 0)) + " " +
                        ExactVector(VectorAt(box, 12)) + " " + Surface(box + 24));
    }
    return lines;
}

std::string Corner(const int16_t* vertices, uint16_t index) {
    const int16_t* v = vertices + index * 3;
    return Format("%d,%d,%d", v[0], v[1], v[2]);
}

Lines FaceLines(const char* label, const uint8_t* triangles, uint32_t count,
                const int16_t* vertices) {
    Lines lines;
    if (!triangles || !vertices) {
        return lines;
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* triangle = triangles + i * kTriangleSize;
        uint16_t indices[3];
        std::memcpy(indices, triangle, sizeof(indices));
        lines.push_back(Format("col %s %s %s %s m=%u l=%u", label,
                               Corner(vertices, indices[0]).c_str(),
                               Corner(vertices, indices[1]).c_str(),
                               Corner(vertices, indices[2]).c_str(), triangle[6], triangle[7]));
    }
    return lines;
}

}  // namespace

Lines CollisionBlock(const uint8_t* colModel) {
    if (!colModel) {
        return {"col none"};
    }
    Lines lines = {"col bounds " + ExactVector(VectorAt(colModel, 0)) + " " +
                   ExactVector(VectorAt(colModel, 12)) + " sphere " +
                   ExactVector(VectorAt(colModel, 24)) + " r=" + Exact(FloatAt(colModel, 36)) +
                   Format(" flags=0x%02X",
                          colModel[game::kColModelFlags] & game::kColModelDefinedFlags)};
    const CollisionData* data = nullptr;
    std::memcpy(&data, colModel + game::kColDataPointer, sizeof(data));
    if (!data) {
        lines.push_back("col data none");
        return lines;
    }
    // The engine reads the shadow faces only with bHasShadowInfo; the COL2
    // loader (0x537EE0) never writes their count and clears the flag.
    const uint8_t flags = data->flags & game::kColDataDefinedFlags;
    const bool shadowInfo = (flags & kFlagShadowInfo) != 0;
    const uint32_t shadowFaces = shadowInfo ? data->numShadowTriangles : 0;
    lines.push_back(Format("col data flags=0x%02X spheres=%u boxes=%u faces=%u lines=%u "
                           "shadowfaces=%u",
                           flags, data->numSpheres, data->numBoxes, data->numTriangles,
                           data->numLines, shadowFaces));
    const Lines shapes = ShapeLines(*data);
    const Lines faces = FaceLines("face", data->triangles, data->numTriangles, data->vertices);
    const Lines shadow = FaceLines("shadow", shadowInfo ? data->shadowTriangles : nullptr,
                                   shadowFaces, data->shadowVertices);
    for (const Lines* block : {&shapes, &faces, &shadow}) {
        lines.insert(lines.end(), block->begin(), block->end());
    }
    return lines;
}

}  // namespace autotest
