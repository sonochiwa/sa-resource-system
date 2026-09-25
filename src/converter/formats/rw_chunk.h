#pragma once

#include "converter/formats/byte_reader.h"

#include <cstdint>
#include <vector>

// RenderWare binary stream chunks: a 12-byte header (type, payload size,
// library stamp) followed by the payload.
namespace formats {

struct Chunk {
    uint32_t type = 0;
    uint32_t libraryId = 0;
    ByteSpan data;
};

// Reads the chunks that exactly fill span.
ParseStatus ReadChunks(ByteSpan span, std::vector<Chunk>& chunks);

// Reads the top-level chunks of a file. IMG entries are padded to whole
// sectors with zeros, so a zero chunk type ends the chunks; any non-zero byte
// after that is reported as leftover.
ParseStatus ReadFileChunks(ByteSpan file, std::vector<Chunk>& chunks);

}
