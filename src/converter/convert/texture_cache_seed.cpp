#include "converter/convert/texture_cache_seed.h"

#include "converter/convert/texture_hints.h"
#include "converter/file_io.h"
#include "texture/cache_key.h"

#include <system_error>

namespace convert {

namespace {

constexpr uint32_t kPlatformDirect3D9 = 9;
constexpr uint32_t kFourCcDxt1 = 0x31545844;
constexpr uint32_t kFourCcDxt3 = 0x33545844;
constexpr uint32_t kFourCcDxt5 = 0x35545844;
constexpr uint8_t kFlagAlpha = 0x01;

int LevelSize(int size, size_t level) {
    const int shifted = size >> level;
    return shifted > 0 ? shifted : 1;
}

}

bool NativeBlockImage(const TextureImage& texture, texture::BlockImage& image) {
    const formats::NativeTexture& native = texture.native;
    if (!texture.hasNative || native.platform != kPlatformDirect3D9 || native.levels.empty()) {
        return false;
    }
    switch (native.direct3dFormat) {
    case kFourCcDxt1: image.format = texture::BlockFormat::kBc1; break;
    case kFourCcDxt3: image.format = texture::BlockFormat::kBc2; break;
    case kFourCcDxt5: image.format = texture::BlockFormat::kBc3; break;
    default: return false;
    }
    image.alpha = image.format == texture::BlockFormat::kBc1 && (native.flags & kFlagAlpha) != 0;
    image.width = native.width;
    image.height = native.height;
    image.levels = native.levels;
    for (size_t level = 0; level < image.levels.size(); ++level) {
        const size_t expected = texture::BlockLevelSize(
            image.format, LevelSize(image.width, level), LevelSize(image.height, level));
        std::vector<uint8_t>& data = image.levels[level];
        // Vanilla TXDs store their smallest mip levels with no data, which the
        // game leaves as the driver allocated them; they take the first block
        // of the last level with data, so the vanilla level count is kept.
        if (data.empty() && level > 0) {
            const std::vector<uint8_t>& previous = image.levels[level - 1];
            const size_t block = texture::BlockLevelSize(image.format, 1, 1);
            for (size_t offset = 0; offset < expected && previous.size() >= block;
                 offset += block) {
                data.insert(data.end(), previous.begin(), previous.begin() + block);
            }
        }
        if (data.size() != expected) {
            return false;
        }
    }
    return true;
}

bool SeedTextureCache(const TextureImage& texture, const std::vector<uint8_t>& png,
                      const std::filesystem::path& cacheDirectory, std::string& error) {
    texture::BlockImage image;
    if (!NativeBlockImage(texture, image)) {
        return true;
    }
    const std::string hash = texture::ContentHash(png.data(), png.size());
    if (hash.empty()) {
        error = "cannot hash the PNG of " + texture.name;
        return false;
    }
    const std::string name = texture::CacheFileName(
        hash, HintCompression(texture.rasterFormat), image.levels.size() > 1);
    const std::filesystem::path path = cacheDirectory / std::filesystem::u8path(name);
    std::error_code code;
    if (std::filesystem::exists(path, code)) {
        return true;
    }
    std::filesystem::create_directories(cacheDirectory, code);
    if (code) {
        error = "cannot create " + PathToUtf8(cacheDirectory) + ": " + code.message();
        return false;
    }
    const std::vector<uint8_t> dds = texture::WriteDds(image);
    return WriteFileBytes(path, dds.data(), dds.size(), error);
}

}
