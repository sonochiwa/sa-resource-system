#include "converter/formats/rw_chunk.h"

#include "converter/ascii_text.h"
#include "converter/binary.h"

namespace formats {

namespace {

constexpr size_t kChunkHeaderSize = 12;

bool ReadChunk(ByteReader& reader, Chunk& chunk) {
    chunk.type = reader.U32();
    const uint32_t size = reader.U32();
    chunk.libraryId = reader.U32();
    if (!reader.Ok()) {
        return false;
    }
    if (size > reader.Remaining()) {
        reader.Fail(ParseFailure::Truncated,
                    "chunk " + FormatHex(chunk.type, 8) + " of " + std::to_string(size) +
                        " bytes at offset " + std::to_string(reader.Offset() - kChunkHeaderSize) +
                        " overruns its parent");
        return false;
    }
    chunk.data = reader.Take(size);
    return true;
}

}

ParseStatus ReadChunks(ByteSpan span, std::vector<Chunk>& chunks) {
    ByteReader reader(span);
    while (reader.Remaining() != 0) {
        Chunk chunk;
        if (!ReadChunk(reader, chunk)) {
            break;
        }
        chunks.push_back(chunk);
    }
    return reader.Finish("the last chunk");
}

ParseStatus ReadFileChunks(ByteSpan file, std::vector<Chunk>& chunks) {
    ByteReader reader(file);
    while (reader.Remaining() >= kChunkHeaderSize &&
           ReadValue<uint32_t>(file.data + reader.Offset()) != 0) {
        Chunk chunk;
        if (!ReadChunk(reader, chunk)) {
            return reader.Status();
        }
        chunks.push_back(chunk);
    }
    const size_t end = reader.Offset();
    for (size_t i = end; i < file.size; ++i) {
        if (file.data[i] != 0) {
            return ParseStatus{ParseFailure::Leftover,
                               std::to_string(file.size - end) + " bytes after the last chunk " +
                                   "are not zero padding"};
        }
    }
    if (chunks.empty()) {
        return InvalidStatus("no chunk at the start of the file");
    }
    return ParseStatus{};
}

}
