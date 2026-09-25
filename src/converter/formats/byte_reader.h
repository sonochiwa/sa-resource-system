#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// Bounds-checked little-endian reading over a borrowed byte range. Every
// parser in this directory reads through it, so a count or offset taken from
// a damaged file can never move a read outside the range.
namespace formats {

struct ByteSpan {
    const uint8_t* data = nullptr;
    size_t size = 0;
};

enum class ParseFailure {
    None,
    // The data ends before the structure does.
    Truncated,
    // The structure ends before the data does.
    Leftover,
    // A value is out of range or inconsistent with another value.
    Invalid,
};

struct ParseStatus {
    ParseFailure failure = ParseFailure::None;
    std::string message;

    bool Ok() const { return failure == ParseFailure::None; }
};

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Rgba {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 0;
};

class ByteReader {
public:
    explicit ByteReader(ByteSpan span) : bytes(span) {}

    // False, and the reader failed, when fewer than count bytes remain.
    bool Has(size_t count);
    // Has(count * itemSize) without overflowing on a damaged count.
    bool HasItems(uint64_t count, size_t itemSize);

    uint8_t U8();
    int8_t I8();
    uint16_t U16();
    int16_t I16();
    uint32_t U32();
    int32_t I32();
    float F32();
    Vec2 ReadVec2();
    Vec3 ReadVec3();
    Rgba ReadRgba();
    // Text up to the first NUL of a fixed-size field.
    std::string FixedString(size_t capacity);
    ByteSpan Take(size_t count);
    void Skip(size_t count);

    size_t Offset() const { return offset; }
    size_t Remaining() const { return bytes.size - offset; }
    bool Ok() const { return status.Ok(); }
    const ParseStatus& Status() const { return status; }

    // Records the first failure only; later reads then return zeros.
    void Fail(ParseFailure failure, const std::string& message);
    // Fails with Leftover unless every byte was read; returns the final status.
    ParseStatus Finish(const char* what);

private:
    const uint8_t* Advance(size_t count);

    ByteSpan bytes;
    size_t offset = 0;
    ParseStatus status;
};

ParseStatus InvalidStatus(const std::string& message);

}
