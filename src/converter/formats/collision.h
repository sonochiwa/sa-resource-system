#pragma once

#include "converter/formats/byte_reader.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Collision models: the COLL, COL2, COL3 and COL4 entries of .col files and
// of the Collision Model clump plugin in vehicle DFFs.
namespace formats {

// Light holds the day brightness in the low nibble and the night brightness
// in the high nibble. Faces of COL2 and later store only material and light.
struct ColSurface {
    uint8_t material = 0;
    uint8_t flag = 0;
    uint8_t brightness = 0;
    uint8_t light = 0;
};

struct ColSphere {
    Vec3 centre;
    float radius = 0.0f;
    ColSurface surface;
};

struct ColBox {
    Vec3 min;
    Vec3 max;
    ColSurface surface;
};

struct ColLine {
    Vec3 start;
    Vec3 end;
};

struct ColFace {
    std::array<uint32_t, 3> vertices{};
    ColSurface surface;
};

// A bounding box over the faces first..last, inclusive, for faster tests.
struct ColFaceGroup {
    Vec3 min;
    Vec3 max;
    uint16_t first = 0;
    uint16_t last = 0;
};

struct ColModel {
    // 1 for COLL up to 4 for COL4.
    uint32_t version = 0;
    std::string name;
    uint16_t modelId = 0;
    Vec3 boundsMin;
    Vec3 boundsMax;
    Vec3 sphereCentre;
    float sphereRadius = 0.0f;
    // COL2 and later: 2 not empty, 8 face groups, 16 shadow mesh.
    uint32_t flags = 0;
    // COL2 and later: the triangle plane offset and the COL4 extra field,
    // both unused by the game.
    uint32_t planesOffset = 0;
    uint32_t col4Extra = 0;
    std::vector<ColSphere> spheres;
    std::vector<ColBox> boxes;
    std::vector<ColLine> lines;
    // COL2 and later store positions as 16-bit fixed point with 7 fraction
    // bits. The stored count is not in the file: it is the vertex area size.
    std::vector<Vec3> vertices;
    std::vector<ColFace> faces;
    std::vector<ColFaceGroup> faceGroups;
    std::vector<Vec3> shadowVertices;
    std::vector<ColFace> shadowFaces;
    // COL2 and later: alignment bytes between the data areas.
    size_t paddingBytes = 0;
};

// Parses one entry at the start of data; entrySize receives its full size.
ParseStatus ParseColModel(ByteSpan data, ColModel& model, size_t& entrySize);

// Whether data starts with COLL, COL2, COL3 or COL4.
bool StartsWithColFourCC(ByteSpan data);

// Parses a COLL body without the entry header: bounds, then the counted
// arrays. Some vehicle DFFs store their Collision Model plugin this way.
ParseStatus ParseHeaderlessColModel(ByteSpan body, ColModel& model);

// Parses the entries of a .col file; zero bytes after the last entry are padding.
ParseStatus ParseColFile(ByteSpan file, std::vector<ColModel>& models);

}
