#include "core/byte_stream.h"

namespace core {

void ByteWriter::Raw(const void* data, size_t size) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    out_.insert(out_.end(), bytes, bytes + size);
}

void ByteWriter::String(const std::string& text) {
    Value(static_cast<uint32_t>(text.size()));
    Raw(text.data(), text.size());
}

bool ByteReader::Raw(void* out, size_t size) {
    if (!ok_ || size_ - offset_ < size) {
        ok_ = false;
        return false;
    }
    if (size > 0) {
        std::memcpy(out, data_ + offset_, size);
    }
    offset_ += size;
    return true;
}

bool ByteReader::String(std::string& text) {
    uint32_t size = 0;
    if (!Value(size) || size_ - offset_ < size) {
        ok_ = false;
        return false;
    }
    text.assign(reinterpret_cast<const char*>(data_ + offset_), size);
    offset_ += size;
    return true;
}

}  // namespace core
