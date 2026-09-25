#pragma once

#include "converter/formats/byte_reader.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Breakable Model geometry plugin: the fragment mesh the game builds when an
// object such as a window shatters.
namespace formats {

struct BreakableTriangle {
    std::array<uint16_t, 3> vertices{};
    uint16_t material = 0;
};

struct BreakableMaterial {
    std::string texture;
    std::string mask;
    // Material colour as three floats; the game multiplies the fragment
    // vertex colours by it.
    Vec3 colour;
};

struct Breakable {
    bool present = false;
    // 0: fragments start at the object origin; any other value: at the centre
    // of its collision bounding box.
    uint32_t positionRule = 0;
    std::vector<Vec3> positions;
    std::vector<Vec2> texCoords;
    std::vector<Rgba> colours;
    std::vector<BreakableTriangle> triangles;
    std::vector<BreakableMaterial> materials;
};

// Fails when a triangle references a missing vertex or material.
ParseStatus ParseBreakable(ByteSpan data, Breakable& breakable);

}
