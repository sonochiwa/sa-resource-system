#include "converter/formats/material_effects.h"

#include "converter/formats/rw_chunk.h"
#include "converter/rw_ids.h"

#include <vector>

namespace formats {

namespace {

constexpr uint32_t kEffectNone = 0;
constexpr uint32_t kEffectBumpMap = 1;
constexpr uint32_t kEffectEnvMap = 2;
constexpr uint32_t kEffectDual = 4;
constexpr uint32_t kEffectUvTransform = 5;
constexpr uint32_t kLastMaterialType = 6;

// Reads a presence flag and, when set, a Texture chunk; keeps its name.
void ReadOptionalTexture(ByteReader& reader, MaterialEffectSlot& slot, size_t index) {
    slot.hasTexture[index] = reader.U32() != 0;
    if (!slot.hasTexture[index]) {
        return;
    }
    const uint32_t type = reader.U32();
    const uint32_t size = reader.U32();
    reader.Skip(4);
    const ByteSpan texture = reader.Take(size);
    if (!reader.Ok()) {
        return;
    }
    std::vector<Chunk> children;
    const ParseStatus status = ReadChunks(texture, children);
    if (type != kChunkTexture || !status.Ok()) {
        reader.Fail(ParseFailure::Invalid, "effect texture is not a valid Texture chunk");
        return;
    }
    for (const Chunk& child : children) {
        if (child.type == kChunkString) {
            slot.textures[index] = ByteReader(child.data).FixedString(child.data.size);
            return;
        }
    }
}

void ReadSlot(ByteReader& reader, MaterialEffectSlot& slot) {
    slot.type = reader.U32();
    switch (slot.type) {
    case kEffectBumpMap:
        slot.coefficient = reader.F32();
        ReadOptionalTexture(reader, slot, 0);
        ReadOptionalTexture(reader, slot, 1);
        break;
    case kEffectEnvMap:
        slot.coefficient = reader.F32();
        slot.frameBufferAlpha = reader.U32();
        ReadOptionalTexture(reader, slot, 0);
        break;
    case kEffectDual:
        slot.sourceBlend = reader.U32();
        slot.destinationBlend = reader.U32();
        ReadOptionalTexture(reader, slot, 0);
        break;
    case kEffectNone:
    case kEffectUvTransform:
        break;
    default:
        reader.Fail(ParseFailure::Invalid, "unknown effect slot type " + std::to_string(slot.type));
        break;
    }
}

}

ParseStatus ParseMaterialEffects(ByteSpan data, MaterialEffects& effects) {
    ByteReader reader(data);
    effects.type = reader.U32();
    if (reader.Ok() && effects.type > kLastMaterialType) {
        reader.Fail(ParseFailure::Invalid, "unknown material effect type " +
                                               std::to_string(effects.type));
    }
    for (MaterialEffectSlot& slot : effects.slots) {
        ReadSlot(reader, slot);
    }
    return reader.Finish("the second effect slot");
}

ParseStatus ParseAtomicMaterialEffects(ByteSpan data, bool& enabled) {
    ByteReader reader(data);
    enabled = reader.U32() != 0;
    return reader.Finish("the atomic effects flag");
}

const char* MaterialEffectName(uint32_t type) {
    static const char* const kNames[] = {"none",         "bump map", "environment map",
                                         "bump and environment map", "dual texture",
                                         "UV transform", "dual texture and UV transform"};
    return type <= kLastMaterialType ? kNames[type] : "unknown";
}

}
