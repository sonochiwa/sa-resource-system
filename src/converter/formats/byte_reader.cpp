#include "converter/formats/byte_reader.h"

#include "converter/binary.h"

namespace formats {

bool ByteReader::Has(size_t count) {
    if (!status.Ok()) {
        return false;
    }
    if (count > Remaining()) {
        Fail(ParseFailure::Truncated, "needs " + std::to_string(count) + " bytes at offset " +
                                          std::to_string(offset) + ", " +
                                          std::to_string(Remaining()) + " left");
        return false;
    }
    return true;
}

bool ByteReader::HasItems(uint64_t count, size_t itemSize) {
    if (!status.Ok()) {
        return false;
    }
    if (itemSize != 0 && count > Remaining() / itemSize) {
        Fail(ParseFailure::Truncated, std::to_string(count) + " items of " +
                                          std::to_string(itemSize) + " bytes at offset " +
                                          std::to_string(offset) + " exceed the " +
                                          std::to_string(Remaining()) + " bytes left");
        return false;
    }
    return true;
}

const uint8_t* ByteReader::Advance(size_t count) {
    if (!Has(count)) {
        return nullptr;
    }
    const uint8_t* position = bytes.data + offset;
    offset += count;
    return position;
}

uint8_t ByteReader::U8() {
    const uint8_t* position = Advance(1);
    return position != nullptr ? *position : 0;
}

int8_t ByteReader::I8() {
    return static_cast<int8_t>(U8());
}

uint16_t ByteReader::U16() {
    const uint8_t* position = Advance(2);
    return position != nullptr ? ReadValue<uint16_t>(position) : 0;
}

int16_t ByteReader::I16() {
    return static_cast<int16_t>(U16());
}

uint32_t ByteReader::U32() {
    const uint8_t* position = Advance(4);
    return position != nullptr ? ReadValue<uint32_t>(position) : 0;
}

int32_t ByteReader::I32() {
    return static_cast<int32_t>(U32());
}

float ByteReader::F32() {
    const uint8_t* position = Advance(4);
    return position != nullptr ? ReadValue<float>(position) : 0.0f;
}

Vec2 ByteReader::ReadVec2() {
    Vec2 value;
    value.x = F32();
    value.y = F32();
    return value;
}

Vec3 ByteReader::ReadVec3() {
    Vec3 value;
    value.x = F32();
    value.y = F32();
    value.z = F32();
    return value;
}

Rgba ByteReader::ReadRgba() {
    Rgba value;
    value.r = U8();
    value.g = U8();
    value.b = U8();
    value.a = U8();
    return value;
}

std::string ByteReader::FixedString(size_t capacity) {
    const uint8_t* position = Advance(capacity);
    if (position == nullptr) {
        return std::string();
    }
    size_t length = 0;
    while (length < capacity && position[length] != 0) {
        ++length;
    }
    return std::string(reinterpret_cast<const char*>(position), length);
}

ByteSpan ByteReader::Take(size_t count) {
    const uint8_t* position = Advance(count);
    return position != nullptr ? ByteSpan{position, count} : ByteSpan{};
}

void ByteReader::Skip(size_t count) {
    Advance(count);
}

void ByteReader::Fail(ParseFailure failure, const std::string& message) {
    if (status.Ok()) {
        status.failure = failure;
        status.message = message;
    }
}

ParseStatus ByteReader::Finish(const char* what) {
    if (status.Ok() && Remaining() != 0) {
        Fail(ParseFailure::Leftover, std::to_string(Remaining()) + " bytes left over after " +
                                         what);
    }
    return status;
}

ParseStatus InvalidStatus(const std::string& message) {
    return ParseStatus{ParseFailure::Invalid, message};
}

}
