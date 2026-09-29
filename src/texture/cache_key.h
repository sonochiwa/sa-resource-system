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

// "<hash>.<compression>.dds", or "<hash>.<compression>.nomips.dds" for a
// texture without mip levels. compression is bc1, bc2 or bc3.
std::string CacheFileName(const std::string& hash, const char* compression, bool mipmaps);

}  // namespace texture
