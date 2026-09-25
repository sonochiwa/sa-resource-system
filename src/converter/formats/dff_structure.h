#pragma once

#include "converter/formats/byte_reader.h"

#include <array>
#include <cstdint>
#include <vector>

// The object layout of a DFF file down to the plugin chunks each object
// carries. Geometry and material bodies are left to librw; this layout exists
// so the Rockstar plugin chunks librw skips can be handed to their parsers
// together with the object that owns them.
namespace formats {

struct PluginChunk {
    uint32_t id = 0;
    ByteSpan data;
};

using PluginList = std::vector<PluginChunk>;

struct DffFrame {
    // Right, up and at axes, then the position, relative to the parent.
    std::array<float, 12> matrix{};
    int32_t parent = -1;
    PluginList plugins;
};

struct DffMaterial {
    PluginList plugins;
};

struct DffGeometry {
    uint32_t format = 0;
    uint32_t triangles = 0;
    uint32_t vertices = 0;
    uint32_t morphTargets = 0;
    // One entry per material slot: -1 for a material stored here, otherwise
    // the index of the earlier slot it repeats.
    std::vector<int32_t> materialSlots;
    // Only the materials stored in full, in stream order.
    std::vector<DffMaterial> materials;
    PluginList plugins;
};

struct DffAtomic {
    int32_t frame = -1;
    int32_t geometry = -1;
    uint32_t flags = 0;
    PluginList plugins;
};

struct DffClump {
    std::vector<DffFrame> frames;
    std::vector<DffGeometry> geometries;
    std::vector<DffAtomic> atomics;
    uint32_t lights = 0;
    uint32_t cameras = 0;
    PluginList plugins;
};

struct DffFile {
    // Payload of the UV Animation Dictionary chunk in front of the clump.
    bool hasUvAnimations = false;
    ByteSpan uvAnimations;
    std::vector<DffClump> clumps;
};

ParseStatus ReadDffFile(ByteSpan file, DffFile& dff);

}
