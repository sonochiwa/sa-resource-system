#include "converter/formats/texture_native.h"

#include "converter/formats/rw_chunk.h"

namespace formats {

namespace {

constexpr uint32_t kChunkStruct = 0x01;
constexpr uint32_t kChunkTextureNative = 0x15;
constexpr uint32_t kChunkTexDictionary = 0x16;
constexpr size_t kNameCapacity = 32;
constexpr uint32_t kRasterPal8 = 0x2000;
constexpr uint32_t kRasterPal4 = 0x4000;
constexpr size_t kPal8Bytes = 256 * 4;
// The files store 32 palette entries for PAL4 rasters.
constexpr size_t kPal4Bytes = 32 * 4;

ParseStatus ParseNative(ByteSpan data, NativeTexture& texture) {
    ByteReader reader(data);
    texture.platform = reader.U32();
    texture.filterAddressing = reader.U32();
    texture.name = reader.FixedString(kNameCapacity);
    texture.mask = reader.FixedString(kNameCapacity);
    texture.rasterFormat = reader.U32();
    texture.direct3dFormat = reader.U32();
    texture.width = reader.U16();
    texture.height = reader.U16();
    texture.depth = reader.U8();
    const uint8_t levels = reader.U8();
    texture.rasterType = reader.U8();
    texture.flags = reader.U8();
    if (!reader.Ok()) {
        return reader.Status();
    }
    if (texture.platform != 8 && texture.platform != 9) {
        return InvalidStatus("native texture " + texture.name + " of platform " +
                             std::to_string(texture.platform));
    }
    const size_t palette = (texture.rasterFormat & kRasterPal8) != 0   ? kPal8Bytes
                           : (texture.rasterFormat & kRasterPal4) != 0 ? kPal4Bytes
                                                                       : 0;
    const ByteSpan paletteBytes = reader.Take(palette);
    texture.palette.assign(paletteBytes.data, paletteBytes.data + paletteBytes.size);
    for (uint8_t level = 0; level < levels && reader.Ok(); ++level) {
        const uint32_t size = reader.U32();
        const ByteSpan bytes = reader.Take(size);
        texture.levels.emplace_back(bytes.data, bytes.data + bytes.size);
    }
    // Some tools pad the structure; the extra bytes carry nothing.
    return reader.Ok() ? ParseStatus{} : reader.Status();
}

}

ParseStatus ParseNativeTextures(ByteSpan file, std::vector<NativeTexture>& textures) {
    std::vector<Chunk> top;
    ParseStatus status = ReadFileChunks(file, top);
    if (!status.Ok()) {
        return status;
    }
    if (top.front().type != kChunkTexDictionary) {
        return InvalidStatus("the file does not start with a texture dictionary");
    }
    std::vector<Chunk> children;
    status = ReadChunks(top.front().data, children);
    if (!status.Ok()) {
        return status;
    }
    for (const Chunk& child : children) {
        if (child.type != kChunkTextureNative) {
            continue;
        }
        std::vector<Chunk> parts;
        status = ReadChunks(child.data, parts);
        if (!status.Ok()) {
            return status;
        }
        if (parts.empty() || parts.front().type != kChunkStruct) {
            return InvalidStatus("native texture without a struct chunk");
        }
        textures.emplace_back();
        status = ParseNative(parts.front().data, textures.back());
        if (!status.Ok()) {
            return status;
        }
    }
    return ParseStatus{};
}

}
