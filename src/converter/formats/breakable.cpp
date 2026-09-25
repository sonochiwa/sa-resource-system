#include "converter/formats/breakable.h"

namespace formats {

namespace {

constexpr size_t kNameSize = 32;
// Per vertex: position, texture coordinate, colour. Per triangle: three
// indices and a material index. Per material: texture, mask, colour.
constexpr size_t kVertexBytes = 12 + 8 + 4;
constexpr size_t kTriangleBytes = 6 + 2;
constexpr size_t kMaterialBytes = kNameSize + kNameSize + 12;

// The header is the game's in-memory BreakInfo_t written out: 16-bit counts
// padded to 32 bits, each followed by pointer fields that are meaningless on disk.
struct Counts {
    uint16_t vertices = 0;
    uint16_t triangles = 0;
    uint16_t materials = 0;
};

Counts ReadHeader(ByteReader& reader, Breakable& breakable) {
    Counts counts;
    breakable.positionRule = reader.U32();
    counts.vertices = reader.U16();
    reader.Skip(2 + 3 * 4);
    counts.triangles = reader.U16();
    reader.Skip(2 + 2 * 4);
    counts.materials = reader.U16();
    reader.Skip(2 + 4 * 4);
    return counts;
}

void ReadVertices(ByteReader& reader, uint16_t count, Breakable& breakable) {
    breakable.positions.resize(count);
    breakable.texCoords.resize(count);
    breakable.colours.resize(count);
    for (Vec3& position : breakable.positions) {
        position = reader.ReadVec3();
    }
    for (Vec2& texCoord : breakable.texCoords) {
        texCoord = reader.ReadVec2();
    }
    for (Rgba& colour : breakable.colours) {
        colour = reader.ReadRgba();
    }
}

void ReadTriangles(ByteReader& reader, uint16_t count, Breakable& breakable) {
    breakable.triangles.resize(count);
    for (BreakableTriangle& triangle : breakable.triangles) {
        for (uint16_t& vertex : triangle.vertices) {
            vertex = reader.U16();
        }
    }
    for (BreakableTriangle& triangle : breakable.triangles) {
        triangle.material = reader.U16();
    }
}

void ReadMaterials(ByteReader& reader, uint16_t count, Breakable& breakable) {
    breakable.materials.resize(count);
    for (BreakableMaterial& material : breakable.materials) {
        material.texture = reader.FixedString(kNameSize);
    }
    for (BreakableMaterial& material : breakable.materials) {
        material.mask = reader.FixedString(kNameSize);
    }
    for (BreakableMaterial& material : breakable.materials) {
        material.colour = reader.ReadVec3();
    }
}

void CheckIndices(ByteReader& reader, const Breakable& breakable) {
    for (size_t i = 0; i < breakable.triangles.size(); ++i) {
        const BreakableTriangle& triangle = breakable.triangles[i];
        for (uint16_t vertex : triangle.vertices) {
            if (vertex >= breakable.positions.size()) {
                reader.Fail(ParseFailure::Invalid, "triangle " + std::to_string(i) +
                                                       " uses missing vertex " +
                                                       std::to_string(vertex));
            }
        }
        if (triangle.material >= breakable.materials.size()) {
            reader.Fail(ParseFailure::Invalid, "triangle " + std::to_string(i) +
                                                   " uses missing material " +
                                                   std::to_string(triangle.material));
        }
    }
}

}

ParseStatus ParseBreakable(ByteSpan data, Breakable& breakable) {
    ByteReader reader(data);
    breakable.present = reader.U32() != 0;
    if (!breakable.present) {
        return reader.Finish("the absent-breakable flag");
    }
    const Counts counts = ReadHeader(reader, breakable);
    if (reader.HasItems(counts.vertices, kVertexBytes)) {
        ReadVertices(reader, counts.vertices, breakable);
    }
    if (reader.HasItems(counts.triangles, kTriangleBytes)) {
        ReadTriangles(reader, counts.triangles, breakable);
    }
    if (reader.HasItems(counts.materials, kMaterialBytes)) {
        ReadMaterials(reader, counts.materials, breakable);
    }
    if (reader.Ok()) {
        CheckIndices(reader, breakable);
    }
    return reader.Finish("the breakable materials");
}

}
