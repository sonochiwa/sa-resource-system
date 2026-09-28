#include "autotest/collision_dump.h"

#include <algorithm>
#include <cstring>

namespace autotest {
namespace {

// CColModel: CBoundingBox (min, max), CSphere (centre, radius), then
// CCollisionData* at 0x2C.
constexpr size_t kColDataPointer = 0x2C;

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
// CCollisionData flags every loader sets: bUsesDisks, bHasFaceGroups and
// bHasShadowInfo.
constexpr uint8_t kDefinedFlags = 0x07;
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
        lines.push_back("col sphere " + Vector(VectorAt(sphere, 0)) + " r=" +
                        Number(FloatAt(sphere, 12)) + " " + Surface(sphere + 16));
    }
    for (uint16_t i = 0; i < data.numBoxes; ++i) {
        const uint8_t* box = data.boxes + i * kBoxSize;
        lines.push_back("col box " + Vector(VectorAt(box, 0)) + " " + Vector(VectorAt(box, 12)) +
                        " " + Surface(box + 24));
    }
    std::sort(lines.begin(), lines.end());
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
        std::string corners[3] = {Corner(vertices, indices[0]), Corner(vertices, indices[1]),
                                  Corner(vertices, indices[2])};
        std::rotate(corners, std::min_element(corners, corners + 3), corners + 3);
        lines.push_back(Format("col %s %s %s %s m=%u l=%u", label, corners[0].c_str(),
                               corners[1].c_str(), corners[2].c_str(), triangle[6],
                               triangle[7]));
    }
    std::sort(lines.begin(), lines.end());
    return lines;
}

}  // namespace

Lines CollisionBlock(const uint8_t* colModel) {
    if (!colModel) {
        return {"col none"};
    }
    Lines lines = {"col bounds " + Vector(VectorAt(colModel, 0)) + " " +
                   Vector(VectorAt(colModel, 12)) + " sphere " + Vector(VectorAt(colModel, 24)) +
                   " r=" + Number(FloatAt(colModel, 36))};
    const CollisionData* data = nullptr;
    std::memcpy(&data, colModel + kColDataPointer, sizeof(data));
    if (!data) {
        lines.push_back("col data none");
        return lines;
    }
    // Loaders of COL1 and COL2 entries set only the first three flag bits and
    // never write the shadow fields, which then hold whatever the allocation
    // held; the shadow data counts only with bHasShadowInfo.
    const uint8_t flags = data->flags & kDefinedFlags;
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
