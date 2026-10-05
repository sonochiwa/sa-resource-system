#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// Image file hashes and the names of texture cache entries (format.md 13.2).
// Shared by the plugin and the converter, which records the hash of each PNG
// in the DDS it writes beside it (format.md 13.1).
namespace texture {

// SHA-256 of an image file's bytes as 64 lowercase hex digits; empty when
// Windows cannot compute it.
std::string ContentHash(const uint8_t* data, size_t size);

// "<hash>.<format>.v<encoder>.dds", or "<hash>.<format>.nomips.v<encoder>.dds"
// for a texture without mip levels. format is bc1, bc2 or bc3, with a suffix
// for normal maps and data; encoder is the encoder version that wrote it.
std::string CacheFileName(const std::string& hash, const std::string& format, bool mipmaps,
                          uint32_t encoder);

}  // namespace texture
