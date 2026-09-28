#include "texture/dds_file.h"

#include <cstring>

namespace texture {
namespace {

// The file magic, "DDS " read as a little-endian uint32.
constexpr uint32_t kMagic = 0x20534444;
constexpr uint32_t kHeaderSize = 124;
constexpr uint32_t kPixelFormatSize = 32;
constexpr size_t kFileHeaderSize = 4 + kHeaderSize;

constexpr uint32_t kFlagCaps = 0x1;
constexpr uint32_t kFlagHeight = 0x2;
constexpr uint32_t kFlagWidth = 0x4;
constexpr uint32_t kFlagPixelFormat = 0x1000;
constexpr uint32_t kFlagMipMapCount = 0x20000;
constexpr uint32_t kFlagLinearSize = 0x80000;
constexpr uint32_t kPixelAlpha = 0x1;
constexpr uint32_t kPixelFourCc = 0x4;
constexpr uint32_t kCapsComplex = 0x8;
constexpr uint32_t kCapsTexture = 0x1000;
constexpr uint32_t kCapsMipMap = 0x400000;
constexpr uint32_t kCaps2CubeMap = 0x200;
constexpr uint32_t kCaps2Volume = 0x200000;

constexpr uint32_t kFourCcDxt1 = 0x31545844;
constexpr uint32_t kFourCcDxt3 = 0x33545844;
constexpr uint32_t kFourCcDxt5 = 0x35545844;

constexpr uint32_t kRasterFormat1555 = 0x0100;
constexpr uint32_t kRasterFormat565 = 0x0200;
constexpr uint32_t kRasterFormat4444 = 0x0300;
constexpr uint32_t kRasterFormatMipmap = 0x8000;

// Field offsets from the start of the file.
constexpr size_t kOffsetFlags = 8;
constexpr size_t kOffsetHeight = 12;
constexpr size_t kOffsetWidth = 16;
constexpr size_t kOffsetLinearSize = 20;
constexpr size_t kOffsetMipMapCount = 28;
constexpr size_t kOffsetPixelFormat = 76;
constexpr size_t kOffsetPixelFlags = 80;
constexpr size_t kOffsetFourCc = 84;
constexpr size_t kOffsetCaps = 108;
constexpr size_t kOffsetCaps2 = 112;

// D3D9 limits a texture to 4096 texels and 13 levels.
constexpr int kMaxSize = 4096;
constexpr uint32_t kMaxLevels = 13;

uint32_t FourCc(BlockFormat format) {
    switch (format) {
    case BlockFormat::kBc2: return kFourCcDxt3;
    case BlockFormat::kBc3: return kFourCcDxt5;
    default: return kFourCcDxt1;
    }
}

void Put(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
}

uint32_t Get(const uint8_t* data, size_t offset) {
    uint32_t value = 0;
    std::memcpy(&value, data + offset, sizeof(value));
    return value;
}

int LevelSize(int size, size_t level) {
    const int shifted = size >> level;
    return shifted > 0 ? shifted : 1;
}

}  // namespace

size_t BlockLevelSize(BlockFormat format, int width, int height) {
    const size_t blocks =
        static_cast<size_t>((width + 3) / 4) * static_cast<size_t>((height + 3) / 4);
    return blocks * (format == BlockFormat::kBc1 ? 8 : 16);
}

uint32_t DxtRasterFormat(const BlockImage& image) {
    const uint32_t pixels = image.format != BlockFormat::kBc1 ? kRasterFormat4444
                            : image.alpha                    ? kRasterFormat1555
                                                             : kRasterFormat565;
    return pixels | (image.levels.size() > 1 ? kRasterFormatMipmap : 0);
}

std::vector<uint8_t> WriteDds(const BlockImage& image) {
    std::vector<uint8_t> bytes(kFileHeaderSize, 0);
    const bool mipmapped = image.levels.size() > 1;
    Put(bytes, 0, kMagic);
    Put(bytes, 4, kHeaderSize);
    Put(bytes, kOffsetFlags, kFlagCaps | kFlagHeight | kFlagWidth | kFlagPixelFormat |
                                 kFlagLinearSize | (mipmapped ? kFlagMipMapCount : 0));
    Put(bytes, kOffsetHeight, static_cast<uint32_t>(image.height));
    Put(bytes, kOffsetWidth, static_cast<uint32_t>(image.width));
    Put(bytes, kOffsetLinearSize,
        static_cast<uint32_t>(BlockLevelSize(image.format, image.width, image.height)));
    Put(bytes, kOffsetMipMapCount, static_cast<uint32_t>(image.levels.size()));
    Put(bytes, kOffsetPixelFormat, kPixelFormatSize);
    const bool alpha = image.format == BlockFormat::kBc1 && image.alpha;
    Put(bytes, kOffsetPixelFlags, kPixelFourCc | (alpha ? kPixelAlpha : 0));
    Put(bytes, kOffsetFourCc, FourCc(image.format));
    Put(bytes, kOffsetCaps, kCapsTexture | (mipmapped ? kCapsComplex | kCapsMipMap : 0));
    for (const std::vector<uint8_t>& level : image.levels) {
        bytes.insert(bytes.end(), level.begin(), level.end());
    }
    return bytes;
}

bool ReadDds(const uint8_t* data, size_t size, BlockImage& image) {
    if (size < kFileHeaderSize || Get(data, 0) != kMagic || Get(data, 4) != kHeaderSize ||
        (Get(data, kOffsetCaps2) & (kCaps2CubeMap | kCaps2Volume)) != 0 ||
        (Get(data, kOffsetPixelFlags) & kPixelFourCc) == 0) {
        return false;
    }
    switch (Get(data, kOffsetFourCc)) {
    case kFourCcDxt1: image.format = BlockFormat::kBc1; break;
    case kFourCcDxt3: image.format = BlockFormat::kBc2; break;
    case kFourCcDxt5: image.format = BlockFormat::kBc3; break;
    default: return false;
    }
    image.alpha = image.format == BlockFormat::kBc1 &&
                  (Get(data, kOffsetPixelFlags) & kPixelAlpha) != 0;
    image.width = static_cast<int>(Get(data, kOffsetWidth));
    image.height = static_cast<int>(Get(data, kOffsetHeight));
    const bool counted = (Get(data, kOffsetFlags) & kFlagMipMapCount) != 0;
    const uint32_t levels = counted ? Get(data, kOffsetMipMapCount) : 1;
    if (image.width < 1 || image.height < 1 || image.width > kMaxSize ||
        image.height > kMaxSize || levels < 1 || levels > kMaxLevels) {
        return false;
    }
    image.levels.clear();
    size_t offset = kFileHeaderSize;
    for (size_t level = 0; level < levels; ++level) {
        const size_t bytes = BlockLevelSize(image.format, LevelSize(image.width, level),
                                            LevelSize(image.height, level));
        if (size - offset < bytes) {
            return false;
        }
        image.levels.emplace_back(data + offset, data + offset + bytes);
        offset += bytes;
    }
    return true;
}

}  // namespace texture
