#pragma once

#include <cstdint>
#include <cstring>

// Reads a value from an unaligned byte buffer. RenderWare and IMG data are
// little-endian, and the tool is built for x86 only, so no byte swap is needed.
template <typename T>
T ReadValue(const uint8_t* bytes) {
    T value;
    std::memcpy(&value, bytes, sizeof(value));
    return value;
}
