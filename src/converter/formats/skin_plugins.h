#pragma once

#include "converter/formats/byte_reader.h"

#include <array>
#include <cstdint>
#include <vector>

// The RenderWare plugins of skinned models: HAnim PLG on frames (bone ID and,
// on one frame, the node table of the animation hierarchy) and Skin PLG on
// geometry (bone weights and inverse bind matrices).
namespace formats {

// rpHANIMPOPPARENTMATRIX and rpHANIMPUSHPARENTMATRIX.
constexpr uint32_t kHAnimPop = 1;
constexpr uint32_t kHAnimPush = 2;

struct HAnimNode {
    int32_t id = 0;
    int32_t index = 0;
    uint32_t flags = 0;
};

struct HAnimFrame {
    int32_t version = 0;
    int32_t id = -1;
    // Only the frame that carries the hierarchy has nodes.
    std::vector<HAnimNode> nodes;
    uint32_t hierarchyFlags = 0;
    int32_t keyFrameSize = 0;
};

struct Skin {
    uint32_t boneCount = 0;
    uint32_t maxWeights = 0;
    std::vector<uint8_t> usedBones;
    // Four bone indices and weights per vertex; unused slots have weight 0.
    std::vector<std::array<uint8_t, 4>> indices;
    std::vector<std::array<float, 4>> weights;
    // One RwMatrix per bone as stored: right, flags, up, pad, at, pad, pos,
    // pad, the flag and pad words kept as their bit patterns.
    std::vector<std::array<uint32_t, 16>> inverseBindMatrices;
    // Split data for bone-limited platforms.
    int32_t boneLimit = 0;
    int32_t meshCount = 0;
    int32_t rleCount = 0;
    std::vector<uint8_t> splitData;
};

ParseStatus ParseHAnimFrame(ByteSpan data, HAnimFrame& frame);
ParseStatus ParseSkin(ByteSpan data, uint32_t vertexCount, Skin& skin);

// A stored matrix word as a float.
float MatrixFloat(uint32_t word);

}
