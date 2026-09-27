#include "converter/formats/skin_plugins.h"

#include <cstring>

namespace formats {

namespace {

constexpr size_t kHAnimNodeSize = 12;
constexpr size_t kMatrixWords = 16;
constexpr size_t kInfluences = 4;

}

ParseStatus ParseHAnimFrame(ByteSpan data, HAnimFrame& frame) {
    ByteReader reader(data);
    frame.version = reader.I32();
    frame.id = reader.I32();
    const uint32_t count = reader.U32();
    if (count > 0) {
        frame.hierarchyFlags = reader.U32();
        frame.keyFrameSize = reader.I32();
        if (reader.HasItems(count, kHAnimNodeSize)) {
            frame.nodes.resize(count);
            for (HAnimNode& node : frame.nodes) {
                node.id = reader.I32();
                node.index = reader.I32();
                node.flags = reader.U32();
            }
        }
    }
    return reader.Finish("the HAnim plugin");
}

ParseStatus ParseSkin(ByteSpan data, uint32_t vertexCount, Skin& skin) {
    ByteReader reader(data);
    skin.boneCount = reader.U8();
    const uint32_t usedCount = reader.U8();
    skin.maxWeights = reader.U8();
    reader.Skip(1);
    if (reader.HasItems(usedCount, 1)) {
        skin.usedBones.resize(usedCount);
        for (uint8_t& bone : skin.usedBones) {
            bone = reader.U8();
        }
    }
    if (reader.HasItems(vertexCount, kInfluences + kInfluences * sizeof(float))) {
        skin.indices.resize(vertexCount);
        skin.weights.resize(vertexCount);
        for (std::array<uint8_t, 4>& indices : skin.indices) {
            for (uint8_t& index : indices) {
                index = reader.U8();
            }
        }
        for (std::array<float, 4>& weights : skin.weights) {
            for (float& weight : weights) {
                weight = reader.F32();
            }
        }
    }
    if (reader.HasItems(skin.boneCount, kMatrixWords * sizeof(uint32_t))) {
        skin.inverseBindMatrices.resize(skin.boneCount);
        for (std::array<uint32_t, 16>& matrix : skin.inverseBindMatrices) {
            for (uint32_t& word : matrix) {
                word = reader.U32();
            }
        }
    }
    skin.boneLimit = reader.I32();
    skin.meshCount = reader.I32();
    skin.rleCount = reader.I32();
    if (skin.meshCount > 0 && skin.rleCount >= 0) {
        const uint64_t size = skin.boneCount + 2ull * (static_cast<uint64_t>(skin.meshCount) +
                                                       static_cast<uint64_t>(skin.rleCount));
        if (reader.HasItems(size, 1)) {
            const ByteSpan split = reader.Take(static_cast<size_t>(size));
            skin.splitData.assign(split.data, split.data + split.size);
        }
    }
    return reader.Finish("the skin plugin");
}

float MatrixFloat(uint32_t word) {
    float value = 0.0f;
    std::memcpy(&value, &word, sizeof(value));
    return value;
}

}
