#include "texture/cache_key.h"

#include <windows.h>
#include <bcrypt.h>

#include <limits>

namespace texture {
namespace {

constexpr size_t kDigestSize = 32;
constexpr char kHexDigits[] = "0123456789abcdef";

}  // namespace

std::string ContentHash(const uint8_t* data, size_t size) {
    if (size > std::numeric_limits<ULONG>::max()) {
        return std::string();
    }
    UCHAR digest[kDigestSize] = {};
    const NTSTATUS status =
        BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(data),
                   static_cast<ULONG>(size), digest, static_cast<ULONG>(kDigestSize));
    if (!BCRYPT_SUCCESS(status)) {
        return std::string();
    }
    std::string hex;
    for (const UCHAR byte : digest) {
        hex.push_back(kHexDigits[byte >> 4]);
        hex.push_back(kHexDigits[byte & 0xF]);
    }
    return hex;
}

std::string CacheFileName(const std::string& hash, const std::string& format, bool mipmaps,
                          uint32_t encoder) {
    return hash + "." + format + (mipmaps ? "" : ".nomips") + ".v" + std::to_string(encoder) +
           ".dds";
}

}  // namespace texture
