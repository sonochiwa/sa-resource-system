#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// Names of texture cache entries (format.md 10.3). Shared by the plugin and
// the converter, which seeds the cache with the vanilla rasters.
namespace texture {

// SHA-256 of an image file's bytes as 64 lowercase hex digits; empty when
// Windows cannot compute it.
std::string ContentHash(const uint8_t* data, size_t size);

// "<hash>.<compression>.dds", or "<hash>.<compression>.nomips.dds" for a
// texture without mip levels. compression is bc1, bc2 or bc3.
std::string CacheFileName(const std::string& hash, const char* compression, bool mipmaps);

}  // namespace texture
