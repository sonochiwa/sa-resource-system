#include "converter/convert/texture_dds.h"

#include "converter/file_io.h"
#include "texture/cache_key.h"

namespace convert {

namespace {

constexpr uint32_t kPlatformDirect3D8 = 8;
constexpr uint32_t kPlatformDirect3D9 = 9;
constexpr uint8_t kDirect3D8Dxt1 = 1;
constexpr uint8_t kDirect3D8Dxt3 = 3;
constexpr uint8_t kDirect3D8Dxt5 = 5;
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
    if (!texture.hasNative || native.levels.empty()) {
        return false;
    }
    if (native.platform == kPlatformDirect3D9) {
        switch (native.direct3dFormat) {
        case kFourCcDxt1: image.format = texture::BlockFormat::kBc1; break;
        case kFourCcDxt3: image.format = texture::BlockFormat::kBc2; break;
        case kFourCcDxt5: image.format = texture::BlockFormat::kBc3; break;
        default: return false;
        }
        image.alpha =
            image.format == texture::BlockFormat::kBc1 && (native.flags & kFlagAlpha) != 0;
    } else if (native.platform == kPlatformDirect3D8) {
        // Direct3D 8 natives store the DXT number in the flags byte and the
        // alpha flag in place of the Direct3D 9 format.
        switch (native.flags) {
        case kDirect3D8Dxt1: image.format = texture::BlockFormat::kBc1; break;
        case kDirect3D8Dxt3: image.format = texture::BlockFormat::kBc2; break;
        case kDirect3D8Dxt5: image.format = texture::BlockFormat::kBc3; break;
        default: return false;
        }
        image.alpha = image.format == texture::BlockFormat::kBc1 && native.direct3dFormat != 0;
    } else {
        return false;
    }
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

bool ContentDds(const TextureImage& texture, const std::vector<uint8_t>& png,
                std::vector<uint8_t>& dds, std::string& error) {
    dds.clear();
    texture::BlockImage image;
    if (!NativeBlockImage(texture, image)) {
        return true;
    }
    image.source = texture::ContentHash(png.data(), png.size());
    if (image.source.empty()) {
        error = "cannot hash the PNG of " + texture.name;
        return false;
    }
    dds = texture::WriteDds(image);
    return true;
}

bool WriteTextureFiles(const TextureImage& texture, const std::filesystem::path& directory,
                       const std::string& name, std::string& error) {
    std::vector<uint8_t> png;
    std::vector<uint8_t> dds;
    if (!EncodePng(texture, png, error) || !ContentDds(texture, png, dds, error) ||
        !WriteFileBytes(directory / std::filesystem::u8path(name + ".png"), png.data(),
                        png.size(), error)) {
        return false;
    }
    return dds.empty() || WriteFileBytes(directory / std::filesystem::u8path(name + ".dds"),
                                         dds.data(), dds.size(), error);
}

}
