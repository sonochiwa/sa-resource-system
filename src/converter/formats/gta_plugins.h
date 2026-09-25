#pragma once

#include "converter/formats/byte_reader.h"

#include <cstdint>
#include <string>
#include <vector>

// Rockstar plugin chunks with a fixed layout: node name (frame), night
// vertex colours (geometry), reflection and specular material (material) and
// pipeline set (atomic).
namespace formats {

// The frame name without a terminator; the chunk size is the length.
struct NodeName {
    std::string name;
    // Bytes that are NUL or outside printable ASCII.
    size_t unusualBytes = 0;
};

// Second vertex colour set for the building pipeline: the geometry prelight
// holds the day colours, this chunk the night colours, one per vertex.
struct NightVertexColours {
    bool present = false;
    std::vector<Rgba> colours;
};

// Environment map parameters of the vehicle pipeline. The game stores the
// scale and offset as fixed point with three fraction bits and the
// shininess as a byte, so values finer than that are lost on load.
struct ReflectionMaterial {
    float scaleX = 0.0f;
    float scaleY = 0.0f;
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    float shininess = 0.0f;
    uint32_t unused = 0;
};

struct SpecularMaterial {
    float level = 0.0f;
    std::string texture;
};

ParseStatus ParseNodeName(ByteSpan data, NodeName& node);
ParseStatus ParseNightVertexColours(ByteSpan data, uint32_t vertexCount,
                                    NightVertexColours& night);
ParseStatus ParseReflectionMaterial(ByteSpan data, ReflectionMaterial& reflection);
ParseStatus ParseSpecularMaterial(ByteSpan data, SpecularMaterial& specular);
ParseStatus ParsePipelineSet(ByteSpan data, uint32_t& pipelineId);

}
