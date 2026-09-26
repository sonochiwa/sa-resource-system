#include "converter/formats/uv_anim_material.h"

#include "converter/formats/rw_chunk.h"
#include "converter/rw_ids.h"

namespace formats {

namespace {

constexpr size_t kNameSize = 32;
constexpr uint32_t kSlotCount = 8;

}

ParseStatus ParseUvAnimMaterial(ByteSpan data, std::vector<UvAnimSlot>& slots) {
    std::vector<Chunk> chunks;
    const ParseStatus status = ReadChunks(data, chunks);
    if (!status.Ok()) {
        return status;
    }
    if (chunks.size() != 1 || chunks[0].type != kChunkStruct) {
        return InvalidStatus("the UV animation plugin does not hold one Struct");
    }
    ByteReader reader(chunks[0].data);
    const uint32_t mask = reader.U32();
    if (mask >> kSlotCount != 0) {
        reader.Fail(ParseFailure::Invalid, "slot mask " + std::to_string(mask));
    }
    for (uint32_t slot = 0; slot < kSlotCount && reader.Ok(); ++slot) {
        if ((mask >> slot & 1) != 0) {
            slots.push_back(UvAnimSlot{slot, reader.FixedString(kNameSize)});
        }
    }
    return reader.Finish("the animation names");
}

}
