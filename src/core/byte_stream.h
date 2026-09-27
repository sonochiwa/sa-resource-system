#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

// Little-endian binary records in memory: the writer appends, the reader
// checks every read against the end and fails from then on.
namespace core {

class ByteWriter {
public:
    explicit ByteWriter(std::vector<uint8_t>& out) : out_(out) {}

    void Raw(const void* data, size_t size);

    template <typename T>
    void Value(const T& value) {
        static_assert(std::is_trivially_copyable_v<T>);
        Raw(&value, sizeof(T));
    }

    void String(const std::string& text);

    // A count, then the elements as stored in memory.
    template <typename T>
    void Array(const std::vector<T>& values) {
        static_assert(std::is_trivially_copyable_v<T>);
        Value(static_cast<uint32_t>(values.size()));
        Raw(values.data(), values.size() * sizeof(T));
    }

private:
    std::vector<uint8_t>& out_;
};

class ByteReader {
public:
    ByteReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    bool Ok() const { return ok_; }
    size_t Offset() const { return offset_; }

    bool Raw(void* out, size_t size);

    template <typename T>
    bool Value(T& value) {
        static_assert(std::is_trivially_copyable_v<T>);
        return Raw(&value, sizeof(T));
    }

    bool String(std::string& text);

    template <typename T>
    bool Array(std::vector<T>& values) {
        static_assert(std::is_trivially_copyable_v<T>);
        uint32_t count = 0;
        if (!Value(count) || (size_ - offset_) / sizeof(T) < count) {
            ok_ = false;
            return false;
        }
        values.resize(count);
        return Raw(values.data(), static_cast<size_t>(count) * sizeof(T));
    }

private:
    const uint8_t* data_;
    size_t size_;
    size_t offset_ = 0;
    bool ok_ = true;
};

}  // namespace core
