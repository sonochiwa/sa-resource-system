#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// A native file: what a loader built from content once, kept in the form the
// game reads fastest (a TXD, an IFP package, a clump record). It starts with
// a header the loaders recognise, then a check block that the loader
// verifies against the running game (names a dictionary left to vehicle.txd,
// for example), then the payload.
namespace native {

enum class Kind : uint32_t {
    kClump = 1,
    kTextureDictionary = 2,
    kAnimationPackage = 3,
};

struct FileView {
    Kind kind = Kind::kClump;
    const uint8_t* check = nullptr;
    size_t checkSize = 0;
    const uint8_t* payload = nullptr;
    size_t payloadSize = 0;
    // Bytes from the start of the file to the payload.
    size_t payloadOffset = 0;
};

// True when the bytes start with the native header.
bool IsNativeFile(const uint8_t* data, size_t size);

// Splits a native file; false when it is not one or is cut short.
bool ReadNativeFile(const uint8_t* data, size_t size, FileView& view);

std::vector<uint8_t> WriteNativeFile(Kind kind, const std::vector<uint8_t>& check,
                                     const std::vector<uint8_t>& payload);

}  // namespace native
